#include "movie.hpp"
#include "toc.hpp"
#include <algorithm>
#include <array>
#include <string_view>

namespace ac4 {
using namespace detail;
namespace {
constexpr unsigned sampleLimit = 1000000;
constexpr unsigned boxLimit = 65536;
using Tag = std::string_view;
struct Box {
    Tag type;
    Bytes body;
};
class Cursor {
    Bytes rest;
public:
    explicit Cursor(Bytes bytes) : rest(bytes) {}
    size_t left() const { return rest.size(); }
    Bytes take(uint64_t n) {
        require(n <= left(),Error::truncated);
        auto out = rest.first(size_t(n));
        rest = rest.subspan(size_t(n));
        return out;
    }
    uint64_t integer(unsigned n) {
        uint64_t v = 0;
        for (auto c : take(n)) v = (v<<8) | c;
        return v;
    }
    unsigned word() { return unsigned(integer(4)); }
    void full() { require(word() == 0,Error::unsupported); }
    void finish() { require(!left(),Error::container); }
    Box box() {
        uint64_t total = word();
        auto label = take(4);
        Tag type(reinterpret_cast<const char*>(label.data()),4);
        unsigned header = 8;
        if (total == 1) {
            header = 16;
            total = integer(8);
        }
        require(total >= header,Error::container);
        return {type,take(total-header)};
    }
};

class Children {
    std::vector<Box> list;
public:
    explicit Children(Bytes bytes) {
        Cursor c(bytes);
        while (c.left()) {
            require(list.size() < boxLimit,Error::limit);
            list.push_back(c.box());
        }
    }
    const std::vector<Box>& all() const { return list; }
    std::optional<Bytes> find(Tag key) const {
        std::optional<Bytes> result;
        for (const auto& box : list) if (box.type == key) {
            require(!result,Error::container);
            result = box.body;
        }
        return result;
    }
    Bytes one(Tag key) const {
        auto value = find(key);
        require(value.has_value(),Error::container);
        return *value;
    }
};

struct Range { uint64_t start, end; };
struct Fragment { uint64_t base; Range body; };
struct Directory {
    std::optional<Range> moov;
    std::vector<Fragment> fragments;
    std::vector<Range> media;
};

// Only the top level needs 64-bit file addressing. Nested cursors borrow
// stable spans from the moov and, for fragmented tracks, one moof at a time.
class Source {
    Bytes memory;
    const VAC4Reader* reader{};
    Bytes read(uint64_t pos,std::span<uint8_t> dst) const {
        require(pos<=size() && dst.size()<=size()-pos,Error::truncated);
        if (!reader) return memory.subspan(size_t(pos),dst.size());
        for (size_t i=0;i<dst.size();) {
            const auto n=std::min<size_t>(65536,dst.size()-i);
            if (reader->read_at(reader->context,pos+i,dst.data()+i,n)!=n) throw VAC4_IO;
            i+=n;
        }
        return dst;
    }
public:
    explicit Source(Bytes file): memory(file) {}
    explicit Source(const VAC4Reader& input):reader(&input) {
        require(input.read_at && input.size && !input.sample_at && !input.sample_count &&
                !input.dac4 && !input.dac4_bytes,Error::container);
    }
    uint64_t size() const {return reader?reader->size:memory.size();}
    Directory directory() const {
        Directory result;
        uint64_t pos=0, budget=256u<<20;
        for (unsigned i=0;pos<size();++i) {
            require(i<boxLimit,Error::limit);
            std::array<uint8_t,8> header{},large{};
            Cursor h(read(pos,header));
            uint64_t length=h.word();
            auto label=h.take(4);
            Tag type(reinterpret_cast<const char*>(label.data()),4);
            unsigned prefix=8;
            if (!length) length=size()-pos; // to EOF, at top level only
            else if (length==1) {
                prefix=16;
                length=Cursor(read(pos+8,large)).integer(8);
            }
            require(length>=prefix,Error::container);
            require(length<=size()-pos,Error::truncated);
            const Range body{pos+prefix,pos+length};
            if (type=="moov" || type=="moof") {
                if (reader) {
                    const auto bytes=length-prefix;
                    require(bytes<=(64u<<20) && bytes<=budget,Error::limit);
                    budget-=bytes;
                }
                if (type=="moov") {
                    require(!result.moov,Error::container);
                    result.moov=body;
                } else result.fragments.push_back({pos,body});
            } else if (type=="mdat") result.media.push_back(body);
            pos=body.end;
        }
        require(result.moov && !result.media.empty(),Error::container);
        return result;
    }
    Bytes metadata(Range body,std::vector<uint8_t>& storage) const {
        auto n=size_t(body.end-body.start);
        if (!reader) return memory.subspan(size_t(body.start),n);
        storage.resize(n);
        return read(body.start,storage);
    }
    Frame clock(const Sample& s,const Frame* previous) const {
        if (!reader) return parse(memory.subspan(size_t(s.offset),s.size),previous);
        // Version 0..2, sequence, optional wait/bitrate and clock occupy
        // at most 24 bits. Never speculate past a short sample into another.
        std::array<uint8_t,3> prefix{};
        require(s.size>=prefix.size(),Error::truncated);
        return readClock(read(s.offset,prefix),previous);
    }
};

void localReference(Bytes dinf, unsigned id) {
    Cursor c(Children(dinf).one("dref"));
    c.full();
    const unsigned n = limited(c.word(),boxLimit);
    require(id && id <= n,Error::container);
    for (unsigned i=1; i<=n; ++i) {
        auto entry = c.box();
        if (i == id) {
            Cursor url(entry.body);
            require(entry.type == "url " && url.word() == 1 && !url.left(),Error::unsupported);
        }
    }
    c.finish();
}

std::optional<Dsi> description(Bytes stsd, const Children& minf) {
    Cursor c(stsd);
    c.full();
    const auto count = limited(c.word(),boxLimit);
    std::optional<Dsi> info;
    for (unsigned i=0; i<count; ++i) {
        auto entry = c.box();
        if (entry.type != "ac-4") continue;
        require(count == 1,Error::unsupported);
        Cursor audio(entry.body);
        audio.take(6);
        localReference(minf.one("dinf"),unsigned(audio.integer(2)));
        require(audio.integer(2) == 0,Error::unsupported);
        audio.take(8); // reserved bytes and channel count
        require(audio.integer(2) == 16,Error::container);
        audio.take(8);
        Children fields(audio.take(audio.left()));
        require(!fields.find("sinf"),Error::unsupported);
        info = dac4(fields.one("dac4"));
    }
    c.finish();
    return info;
}

unsigned mediaScale(Bytes mdhd) {
    Cursor h(mdhd);
    auto version = h.word();
    require(version == 0 || version == 0x01000000,Error::unsupported);
    h.take(version ? 16 : 8);
    auto scale = h.word();
    h.take(version ? 12 : 8);
    h.finish();
    return scale;
}

void sizes(const Children& table, Movie& m) {
    auto compact=table.find("stz2"), regular=table.find("stsz");
    require(bool(compact)!=bool(regular),Error::container);
    Cursor c(compact?*compact:*regular);
    c.full();
    const unsigned field=c.word(); // common size, or 24 reserved bits and field_size
    const unsigned common=compact?0:limited(field,frameLimit);
    const unsigned width=compact?field:32;
    if (compact) require(width==4 || width==8 || width==16,Error::container);
    const unsigned count = limited(c.word(),sampleLimit);
    require(count && c.left() == (common ? 0 : (width*count+7)/8),Error::container);
    m.samples.reserve(count);
    unsigned packed=0;
    for (unsigned i=0; i<count; ++i) {
        unsigned size=common;
        if (width==4) {
            if (!(i&1)) packed=unsigned(c.integer(1));
            size=(i&1)?packed&15:packed>>4;
        } else if (!common) size=limited(unsigned(c.integer(width/8)),frameLimit);
        require(size != 0,Error::container);
        m.samples.push_back({0,size,0,false});
    }
    if (width==4 && (count&1)) require(!(packed&15),Error::container);
}

void timing(const Children& table, Movie& m) {
    Cursor c(table.one("stts"));
    c.full();
    const auto runs = limited(c.word(),sampleLimit);
    require(c.left() == 8*runs,Error::container);
    size_t i = 0;
    for (unsigned r=0; r<runs; ++r) {
        const auto n = c.word();
        const auto delta = c.word();
        require(n && n <= m.samples.size()-i,Error::container);
        for (unsigned j=0; j<n; ++j) m.samples[i++].delta = delta;
    }
    require(i == m.samples.size(),Error::container);
    if (auto stss = table.find("stss")) {
        Cursor syncs(*stss);
        syncs.full();
        unsigned count = limited(syncs.word(),sampleLimit);
        require(syncs.left() == 4*count,Error::container);
        unsigned last = 0;
        while (count--) {
            const unsigned sample = syncs.word();
            require(sample > last && sample <= m.samples.size(),Error::container);
            m.samples[sample-1].independent = true;
            last = sample;
        }
    } else for (auto& sample : m.samples) sample.independent = true;
    require(m.samples.front().independent,Error::container);
}

void offsets(const Children& table, const std::vector<Range>& media, Movie& m) {
    auto narrow = table.find("stco");
    auto wide = table.find("co64");
    require(bool(narrow) != bool(wide),Error::container);
    Cursor locations(wide ? *wide : *narrow);
    locations.full();
    const auto chunks = limited(locations.word(),sampleLimit);
    require(chunks && chunks <= m.samples.size() && locations.left() == chunks*(wide?8:4),Error::container);
    Cursor map(table.one("stsc"));
    map.full();
    const unsigned entries = limited(map.word(),chunks);
    require(entries && map.left() == entries*12 && map.word() == 1,Error::container);
    std::vector<Range> occupied;
    occupied.reserve(chunks);
    size_t sample = 0;
    unsigned first = 1;
    for (unsigned i=0; i<entries; ++i) {
        const auto perChunk = map.word();
        require(perChunk && map.word() == 1,Error::container);
        const auto next = i+1 == entries ? chunks+1 : map.word();
        require(next > first && next <= chunks+1,Error::container);
        require(i+1 == entries || next <= chunks,Error::container);
        for (unsigned chunk=first; chunk<next; ++chunk) {
            auto pos = locations.integer(wide ? 8 : 4);
            const auto it = std::upper_bound(media.begin(),media.end(),pos,
                [](uint64_t offset, Range r){ return offset < r.start; });
            require(it != media.begin(),Error::container);
            const auto end = (it-1)->end;
            require(pos < end && perChunk <= m.samples.size()-sample,Error::container);
            const auto start = pos;
            for (unsigned j=0; j<perChunk; ++j) {
                Sample& s = m.samples[sample++];
                require(s.size <= end-pos,Error::container);
                s.offset = pos;
                pos += s.size;
            }
            occupied.push_back({start,pos});
        }
        first = next;
    }
    require(sample == m.samples.size(),Error::container);
    std::sort(occupied.begin(),occupied.end(),[](Range a, Range b){return a.start<b.start;});
    for (size_t i=1; i<occupied.size(); ++i)
        require(occupied[i-1].end <= occupied[i].start,Error::container);
}

struct Defaults {
    unsigned description, duration, size, flags;
};

Defaults trackDefaults(const Children& moov, unsigned id) {
    Children mvex(moov.one("mvex"));
    std::optional<Defaults> defaults;
    for (const auto& box : mvex.all()) if (box.type=="trex") {
        Cursor c(box.body);
        c.full();
        if (c.word()!=id) continue;
        require(!defaults,Error::container);
        defaults=Defaults{c.word(),c.word(),c.word(),c.word()};
        c.finish();
    }
    require(defaults.has_value(),Error::container);
    return *defaults;
}

unsigned trackId(Bytes tkhd) {
    Cursor h(tkhd);
    const auto version=h.word()>>24;
    require(version<=1,Error::unsupported);
    h.take(version ? 16 : 8);
    const auto id=h.word();
    require(id,Error::container);
    return id;
}

uint64_t shifted(uint64_t base, unsigned value, uint64_t limit) {
    // trun data_offset is signed, including the most negative 32-bit value.
    require(base<=limit,Error::container);
    if (value & 0x80000000u) {
        const auto distance=0x100000000ull-value;
        require(distance<=base,Error::container);
        return base-distance;
    }
    require(value<=limit-base,Error::container);
    return base+value;
}

void readRun(Bytes bytes, Defaults defaults, uint64_t base, uint64_t fileSize,
             uint64_t& pos, uint64_t& time, Movie& m) {
    Cursor c(bytes);
    const unsigned flags=c.word();
    require((flags & ~0x01000705u)==0 && (flags & 0x404)!=0x404,Error::unsupported);
    auto count=limited(c.word(),sampleLimit-unsigned(m.samples.size()));
    require(count>0,Error::container);
    if (flags & 1) pos=shifted(base,c.word(),fileSize);
    auto firstFlags=(flags & 4) ? c.word() : defaults.flags;
    for (unsigned i=0; i<count; ++i) {
        auto duration=(flags & 0x100) ? c.word() : defaults.duration;
        auto size=(flags & 0x200) ? c.word() : defaults.size;
        auto sampleFlags=(flags & 0x400) ? c.word() : (i ? defaults.flags : firstFlags);
        const bool independent=!(sampleFlags & 0x10000);
        require((flags & 0x404) || independent,Error::container);
        require(size && size<=frameLimit && pos<=fileSize && size<=fileSize-pos,Error::container);
        require(duration && time<=UINT64_MAX-duration,Error::container);
        m.samples.push_back({pos,size,duration,independent});
        pos+=size;
        time+=duration;
    }
    c.finish();
}

void fragments(const Source& file, const Directory& top, const Children& moov, const Children& trak,
               const Children& table, Movie& m) {
    // Accept a complete local initialization segment with empty sample tables.
    require(!table.find("stz2"),Error::unsupported);
    for (auto key : {"stts","stsc","stsz"}) {
        Cursor c(table.one(key));
        c.full();
        if (Tag(key)=="stsz") c.word();
        require(c.word()==0,Error::unsupported);
        c.finish();
    }
    const auto small=table.find("stco"), wide=table.find("co64");
    require(bool(small)!=bool(wide),Error::container);
    Cursor empty(small ? *small : *wide);
    empty.full();
    require(empty.word()==0,Error::unsupported);
    empty.finish();

    const auto id=trackId(trak.one("tkhd"));
    std::vector<unsigned> known;
    for (const auto& entry : moov.all()) if (entry.type=="trak")
        known.push_back(trackId(Children(entry.body).one("tkhd")));
    std::sort(known.begin(),known.end());
    require(std::adjacent_find(known.begin(),known.end())==known.end(),Error::container);
    const auto initial=trackDefaults(moov,id);
    uint64_t time=0;
    std::vector<uint8_t> storage;
    for (const auto& box : top.fragments) {
        Children moof(file.metadata(box.body,storage));
        bool found=false;
        unsigned ordinal=0;
        for (const auto& entry : moof.all()) if (entry.type=="traf") {
            ++ordinal;
            Children traf(entry.body);
            Cursor h(traf.one("tfhd"));
            const auto flags=h.word();
            const auto track=h.word();
            require(std::binary_search(known.begin(),known.end(),track),Error::container);
            if (track!=id) continue;
            require(!found && !traf.find("senc"),Error::unsupported);
            found=true;
            require((flags & ~0x2003bu)==0 && (flags & 0x20001)!=0x20001,Error::unsupported);
            require(ordinal==1 || (flags & 0x20001),Error::unsupported);
            const uint64_t base=(flags & 1) ? h.integer(8) : box.base;
            auto defaults=initial;
            if (flags & 2) defaults.description=h.word();
            if (flags & 8) defaults.duration=h.word();
            if (flags & 16) defaults.size=h.word();
            if (flags & 32) defaults.flags=h.word();
            h.finish();
            require(defaults.description==1,Error::unsupported);
            if (auto tfdt=traf.find("tfdt")) {
                Cursor t(*tfdt);
                const auto version=t.word();
                require(version==0 || version==0x01000000,Error::unsupported);
                const auto stamp=t.integer(version ? 8 : 4);
                if (m.samples.empty()) time=stamp;
                require(time==stamp,Error::container);
                t.finish();
            }
            const auto first=m.samples.size();
            uint64_t pos=base;
            for (const auto& run : traf.all()) if (run.type=="trun")
                readRun(run.body,defaults,base,file.size(),pos,time,m);
            require(m.samples.size()>first && m.samples[first].independent,Error::container);
        }
    }
    require(!m.samples.empty(),Error::container);
    const auto& media=top.media;
    std::vector<Range> occupied;
    occupied.reserve(m.samples.size());
    for (const auto& sample : m.samples) {
        const auto it=std::upper_bound(media.begin(),media.end(),sample.offset,
            [](uint64_t pos,Range r){ return pos<r.start; });
        require(it!=media.begin() && sample.offset+sample.size<=(it-1)->end,Error::container);
        occupied.push_back({sample.offset,sample.offset+sample.size});
    }
    std::sort(occupied.begin(),occupied.end(),[](Range a,Range b){return a.start<b.start;});
    for (size_t i=1; i<occupied.size(); ++i)
        require(occupied[i-1].end<=occupied[i].start,Error::container);
}

void editList(const Children& moov,const Children& track,Movie& m) {
    auto edts=track.find("edts");
    if (!edts) return;
    Cursor e(Children(*edts).one("elst"));
    auto version=e.word();
    require(version==0 || version==0x01000000,Error::unsupported);
    const unsigned count=e.word(),width=version?8:4;
    require(count && count<=4096,Error::limit);
    require(e.left()==count*(2*width+4),Error::container);
    Cursor h(moov.one("mvhd"));
    auto flags=h.word();
    require(flags==0 || flags==0x01000000,Error::unsupported);
    h.take(flags?16:8);
    unsigned scale=h.word();
    m.editScale=scale;
    auto convert=[&](uint64_t value,unsigned clock) {
        require(clock && value<=UINT64_MAX/m.info.baseHz,Error::container);
        auto units=value*m.info.baseHz;
        require(units%clock==0,Error::unsupported);
        return units/clock;
    };
    // Cap the expanded schedule at the unedited sample-table budget.
    uint64_t left=uint64_t(sampleLimit)*2048;
    for (unsigned j=0;j<count;++j) {
        uint64_t length=convert(e.integer(width),scale);
        uint64_t start=e.integer(width);
        const bool empty=start==(version?UINT64_MAX:UINT32_MAX);
        require((empty || !(start>>(width*8-1))) && e.word()==65536,Error::unsupported);
        require(length && length<=left,Error::limit);
        left-=length;
        m.edits.push_back({empty?0:convert(start,m.timescale),length,empty});
    }
    e.finish();
    if (count==1 && !m.edits.front().empty) m.edit=m.edits.front();
}
enum class ClockScope { all, first };
void checkSamples(const Source& file,Movie& m,SyncPolicy policy,ClockScope scope) {
    const auto r = m.info.rate;
    const bool five = m.timescale == 240000;
    if (five) require(r == 3 || r == 8 || r == 11,Error::container);
    else require(r != 8 && r != 11 && m.timescale == m.info.baseHz,Error::container);
    uint64_t total=0;
    std::optional<Frame> prev;
    for (auto& sample : m.samples) {
        auto f = file.clock(sample,prev ? &*prev : nullptr);
        require(f.version == m.info.bitstreamVersion && f.baseHz == m.info.baseHz &&
                f.rate == r,Error::container);
        if (f.independent!=sample.independent) {
            require(prev || f.independent,Error::container);
            require(policy==SyncPolicy::fromToc,Error::syncConflict);
            sample.independent=f.independent;
            ++m.repaired;
        }
        const unsigned ticks = five ? (r == 3 ? 8008 : r == 8 ? 4004 : 2002) : f.samples;
        require(sample.delta == ticks,Error::container);
        sample.sourceChange=f.sourceChange;
        sample.sequence=uint16_t(f.sequence);
        sample.samples=uint16_t(f.samples);
        sample.phase=uint8_t(f.phase);
        // A catalogue is a first-TOC probe. Only an open validates the
        // remaining clocks and the edit extents against their total.
        if (scope==ClockScope::first) return;
        total+=f.samples;
        prev = std::move(f);
    }
    // Edit durations count ticks of the movie clock, often 600 a second. A
    // writer that rounds the last one up lands just past the final sample.
    // Trim less than one tick there. Anything longer is still refused.
    for (auto& e:m.edits) if (!e.empty) {
        require(e.start<=total,Error::container);
        const auto room=total-e.start;
        if (e.length<=room) continue;
        require(room && e.length-room<=m.info.baseHz &&
                (e.length-room)*m.editScale<m.info.baseHz,Error::container);
        e.length=room;
    }
    if (m.edit) m.edit=m.edits.front();
}
Movie indexMovie(const Source& file,SyncPolicy policy,ClockScope scope) {
    const auto top=file.directory();
    std::vector<uint8_t> storage;
    Children moov(file.metadata(*top.moov,storage));
    std::optional<Movie> selected;
    for (const auto& track : moov.all()) {
        if (track.type != "trak") continue;
        Children trak(track.body);
        Children mdia(trak.one("mdia"));
        Cursor h(mdia.one("hdlr"));
        h.full();
        h.take(4);
        if (h.word() != 0x736f756e) continue;
        Children minf(mdia.one("minf"));
        Children table(minf.one("stbl"));
        auto d = description(table.one("stsd"),minf);
        if (!d) continue;
        require(!selected && !table.find("ctts") && !table.find("senc"),Error::unsupported);
        Cursor sound(minf.one("smhd"));
        sound.full();
        sound.take(4);
        sound.finish();
        auto& m = selected.emplace();
        m.info = std::move(*d);
        m.timescale = mediaScale(mdia.one("mdhd"));
        if (!top.fragments.empty()) fragments(file,top,moov,trak,table,m);
        else {
            sizes(table,m);
            timing(table,m);
            offsets(table,top.media,m);
        }
        editList(moov,trak,m);
        checkSamples(file,m,policy,scope);
    }
    require(selected.has_value(),Error::container);
    return std::move(*selected);
}
}

Movie movie(Bytes file,SyncPolicy policy) {
    return indexMovie(Source(file),policy,ClockScope::all);
}
Movie movieReader(const VAC4Reader& reader,SyncPolicy policy) {
    return indexMovie(Source(reader),policy,ClockScope::all);
}
Sample firstMovieSample(const VAC4Reader& reader) {
    auto m=indexMovie(Source(reader),SyncPolicy::strict,ClockScope::first);
    require(!m.samples.empty(),Error::container);
    return m.samples.front();
}
}
