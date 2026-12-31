#include "timeline.hpp"
#include "toc.hpp"
#include "mix.hpp"
#include <algorithm>
#include <array>
namespace ac4 {
using detail::require;
namespace {
unsigned ticks(unsigned rate,unsigned phase,unsigned scale=1) {
    // Fractional sample durations in fifths for the three nonintegral rates.
    unsigned fifths=rate==3?8008:rate==8?4004:2002;
    fifths*=scale;
    return fifths*(phase+1)/5-fifths*phase/5;
}
struct Entry {
    uint64_t start;
    size_t offset;
    unsigned size;
    unsigned count:16;
    unsigned sync:1,reset:1;
    unsigned phase:3;
    unsigned splice:1=0,crc:1=0,extended:1=0;
};
static_assert(sizeof(Entry)<=24);
struct Cursor {
    Timeline::Decoder decoder;
    unsigned next{};
    std::vector<float> pcm;
    bool waiting{},concealed{};
    explicit Cursor(const Timeline::Decoder& source):decoder(source) {}
};
}
struct Timeline::State {
    Bytes file,partner;
    std::vector<AccessUnit> related;
    std::deque<Entry> index,parts;
    unsigned fraction=1,slotsPerUnit{};
    // The first transmission owns the complete presentation metadata.
    unsigned grouping(const Frame& f) const {
        if (const auto* music=std::get_if<Music>(&initial))
            return f.presentations[music->resolve(f)].fraction;
        const auto& objects=std::get<ObjectProgram>(initial);
        if (objects.complete) return f.presentations[objects.position(f)].fraction;
        auto group=objects.group;
        unsigned ratio=0;
        for (auto& p:f.presentations) for (unsigned id:p.groups) if (id==group) {
            require(!ratio || ratio==p.fraction);
            ratio=p.fraction;
        }
        require(ratio);
        return ratio;
    }
    // Each fragment needs a separate buffer until assembly finishes.
    std::optional<VAC4Reader> reader;
    std::array<std::vector<uint8_t>,4> storage;
    void fetch(uint64_t offset,std::span<uint8_t> dest) const {
        auto& r=*reader;
        require(offset<=r.size && dest.size()<=r.size-offset,Error::truncated);
        if (r.read_at(r.context,offset,dest.data(),dest.size())!=dest.size()) throw VAC4_IO;
    }
    Bytes packet(const Entry& e,unsigned slot=0) {
        if (!reader) return file.subspan(e.offset,e.size);
        auto& data=storage.at(slot);
        if (e.crc) {
            const unsigned prefix=e.extended?7:4;
            require(e.offset>=prefix);
            data.resize(prefix+e.size+2);
            fetch(e.offset-prefix,data);
            const auto header=ac4::sync(data);
            require(header.protectedByCRC && header.header==prefix && header.length==e.size);
            return Bytes(data).subspan(prefix,e.size);
        }
        data.resize(e.size);
        fetch(e.offset,data);
        return data;
    }
    Frame firstToc(const Entry& entry) {
        if (!reader) return parse(packet(entry));
        struct Header final : detail::ByteSource {
            const State& state;
            uint64_t base;
            size_t cached=SIZE_MAX;
            uint8_t value{};
            Header(const State& source,uint64_t offset):state(source),base(offset) {}
            uint8_t byteAt(size_t index) override {
                if (index!=cached) {
                    state.fetch(base+index,std::span(&value,1));
                    cached=index;
                }
                return value;
            }
        } header(*this,entry.offset);
        return detail::readToc(detail::Bits(header,entry.size),entry.size,nullptr);
    }
    template<class Append>
    void scanReader(Append append) {
        auto& r=*reader;
        std::optional<Frame> previous;
        uint64_t offset=0;
        unsigned tags=0;
        for (unsigned i=0;r.sample_at?i<r.sample_count:offset<r.size;) {
            uint32_t size=0;
            bool crc=false,extended=false;
            if (r.sample_at) {
                if (r.sample_at(r.context,i,&offset,&size)!=1) throw VAC4_IO;
            } else {
                std::array<uint8_t,10> b{};
                auto head=std::span(b);
                fetch(offset,head.first(4));
                if (b[0]=='I' && b[1]=='D' && b[2]=='3') {
                    require(++tags<=65536,Error::limit);
                    fetch(offset+4,head.subspan(4));
                    require((b[3]==3 || b[3]==4) && b[4]!=255 &&
                            !(b[5]&(b[3]==3?31:15)),Error::unsupported);
                    unsigned length=0;
                    for (unsigned k=6;k<10;++k) {
                        require(b[k]<128);
                        length=length*128+b[k];
                    }
                    require(length<=(16u<<20),Error::limit);
                    require(length<=r.size-offset-10,Error::truncated);
                    offset+=10+length;
                    if (b[5]&16) {
                        std::array<uint8_t,10> footer{};
                        fetch(offset,footer);
                        require(footer[0]=='3' && footer[1]=='D' && footer[2]=='I' &&
                                std::equal(footer.begin()+3,footer.end(),b.begin()+3));
                        offset+=10;
                    }
                    continue;
                }
                require(b[0]==0xac && (b[1]==0x40 || b[1]==0x41),Error::badSync);
                crc=b[1]==0x41;
                size=b[2]*256u+b[3];
                offset+=4;
                if (size==65535) {
                    fetch(offset,head.first(3));
                    size=(b[0]<<16)|(b[1]<<8)|b[2];
                    offset+=3;
                    extended=true;
                }
            }
            require(size>=3 && size<=detail::frameLimit && offset<=r.size &&
                    size+2*unsigned(crc)<=r.size-offset,Error::truncated);
            std::array<uint8_t,3> prefix{};
            fetch(offset,prefix);
            auto f=detail::readClock(prefix,previous?&*previous:nullptr);
            append(AccessUnit{size_t(offset),size,f.sequence,f.rate,f.baseHz,f.phase,
                              f.samples,0,f.independent,f.sourceChange});
            index.back().crc=crc;
            index.back().extended=extended;
            previous=std::move(f);
            offset+=size+2*unsigned(crc);
            ++i;
        }
    }
    void groupFrames(const Frame& firstHeader) {
        fraction=grouping(firstHeader);
        if (fraction==1) return;
        require((fraction==2 || fraction==4) && index.size()%fraction==0);
        parts.swap(index);

        for (size_t i=0;i<parts.size();i+=fraction) {
            auto unit=parts[i];
            bool lost=false;
            for (unsigned j=0;j<fraction;++j) {
                const auto& part=parts[i+j];
                require(!j || !part.sync,Error::unsupported);
                if (!part.size || (j && part.reset)) lost=true;
                if (j) unit.count+=part.count;
            }
            if (lost) {
                // II 5.1.3. Never concatenate an incomplete audio payload.
                // The scanner inserts only counted gaps. Check that the
                // surviving fragments still occupy the expected positions.
                require(recover,Error::unsupported);
                for (unsigned j=0;j<fraction;++j) {
                    const auto& part=parts[i+j];
                    if (!part.size) continue;
                    auto header=parse(packet(part));
                    require(header.sequence%fraction==j && grouping(header)==fraction);
                }
                unit.reset=true;
                unit.splice=unit.sync=false;
            }
            index.push_back(unit);
        }
    }
    std::pair<Frame,std::vector<uint8_t>> assemble(unsigned unit) {
        auto firstSpan=packet(index[unit]);
        Frame header=parse(firstSpan);
        require(header.sequence%fraction==0 && header.rate>=5 && header.rate<=12 &&
                grouping(header)==fraction && (fraction==2 || header.rate>=10));
        std::array<Frame,4> frames;
        std::array<Bytes,4> spans{};
        spans[0]=firstSpan;
        frames[0]=header;
        uint64_t size=header.tocBytes;
        for (unsigned j=0;j<fraction;++j) {
            if (j) {
                spans[j]=packet(parts[unit*fraction+j],j);
                frames[j]=parse(spans[j],&frames[j-1]);
                auto& f=frames[j];
                require(!f.sourceChange && f.sequence%fraction==j && f.version==header.version &&
                        f.streams.size()==header.streams.size() && grouping(f)==fraction);
                // The first TOC owns the reconstructed unit. Verify its
                // presentation routes before attaching later fragments.
                for (unsigned id=0;id<header.presentations.size();++id) {
                    const auto& p=header.presentations[id];
                    if (p.fraction!=fraction) continue;
                    require(detail::sameRoute(header,f,id));
                    if (p.metadata) require(!f.streams[*p.metadata].size);
                }
            }
            for (auto& s:frames[j].streams) size+=s.size;
        }
        require(size<=detail::frameLimit,Error::limit);
        std::vector<uint8_t> data(firstSpan.begin(),firstSpan.begin()+header.tocBytes);
        data.reserve(size);
        for (unsigned k=0;k<header.streams.size();++k) {
            auto& slice=header.streams[k];
            slice.offset=unsigned(data.size());
            for (unsigned j=0;j<fraction;++j) {
                auto part=frames[j].streams[k];
                auto bytes=spans[j].subspan(part.offset,part.size);
                data.insert(data.end(),bytes.begin(),bytes.end());
            }
            slice.size=unsigned(data.size())-slice.offset;
        }
        for (auto& p:header.presentations) if (p.fraction==fraction) p.fraction=1;
        header.rate-=header.rate<10?5:fraction==2?3:8;
        header.internalSamples*=fraction;
        header.phase=(header.sequence/fraction)%5;
        header.samples=index[unit].count;
        return {std::move(header),std::move(data)};
    }
    std::unique_ptr<Cursor> work,checkpoint;
    std::vector<std::unique_ptr<Cursor>> anchors;
    Decoder initial;
    unsigned hz{},width{},warm{};
    uint32_t active{};
    std::optional<unsigned> mode;
    bool modeChanged{},approximate{};
    uint64_t first{},duration{};
    bool recover;
    struct Segment {
        uint64_t at,source,length;
        bool empty;
    };
    std::vector<Segment> segments;
    void highRate(const Music& music,unsigned rate,const Frame& head) {
        const auto& p=head.presentations[music.resolve(head)];
        if (p.groups.empty()) return;
        const auto& g=head.groups[p.groups.front()];
        if (!g.hsf || g.audio.empty()) return;
        const auto scale=g.audio.front().sampleMultiplier;
        require((scale==2 || scale==4) && hz==48000 && fraction==1,Error::unsupported);
        hz*=scale;
        uint64_t total=0;
        for (auto& e:index) {
            e.start=total;
            // Scale the rational duration before taking differences of floors.
            e.count=rate==3 || rate==8 || rate==11 ? ticks(rate,e.phase,scale) : e.count*scale;
            total+=e.count;
        }
        duration=total;
    }
    void build(const Window& w) {
        const Bytes bytes(file);
        require(reader || (!bytes.empty() && bytes.size()<=(256u<<20) &&
                partner.size()<=(256u<<20)-bytes.size()),Error::limit);
        if (!partner.empty()) {
            require((w.forceRaw || rawPrefix(bytes)) && !w.recover && !w.dsiStereo,Error::unsupported);
            related=scanRaw(partner).frames;
        }
        unsigned rate=0;
        std::vector<MediaEdit> edits;
        auto append=[&](const AccessUnit& u) {
            if (index.empty()) {rate=u.rate;hz=u.baseHz;}
            require(u.rate==rate && u.baseHz==hz,Error::unsupported);
            require(index.size()+u.missing<(reader?1400000:1000000),Error::limit);
            const bool splice=u.discontinuity && !u.sequence && u.independent && !index.empty();
            require(recover || !u.discontinuity || splice);
            for (unsigned j=u.missing;j>0;--j) {
                unsigned phase=(u.phase+65-j)%5;
                auto count=rate==3 || rate==8 || rate==11?ticks(rate,phase):u.samples;
                index.push_back({duration,0,0,count,false,true,phase});
                duration+=count;
            }
            index.push_back({duration,u.offset,u.size,u.samples,u.independent,u.discontinuity && !splice,u.phase,splice});
            duration+=u.samples;
        };
        if (reader) {
            if (w.dsiStereo) {
                auto* music=std::get_if<Music>(&initial);
                require(music && reader->dac4 && reader->dac4_bytes,Error::stereoDescription);
                music->selectDsiStereo(dac4(Bytes(reader->dac4,reader->dac4_bytes)));
            }
            scanReader(append);
        } else if (w.forceRaw || rawPrefix(bytes)) {
            require(!w.dsiStereo,Error::stereoDescription);
            auto scan=scanRaw(bytes,recover);
            if (!related.empty()) {
                require(related.size()==scan.frames.size());
                for (unsigned i=0;i<related.size();++i) {
                    const auto& left=scan.frames[i];
                    const auto& right=related[i];
                    require(!left.discontinuity && !right.discontinuity && left.sequence==right.sequence &&
                            left.rate==right.rate && left.baseHz==right.baseHz && left.independent==right.independent);
                }
            }
            for (const auto& u:scan.frames) append(u);
        } else {
            auto track=movie(bytes,w.sync);
            if (w.dsiStereo) {
                auto* music=std::get_if<Music>(&initial);
                require(music,Error::unsupported);
                music->selectDsiStereo(track.info);
            }
            std::optional<Frame> prior;
            for (auto& s:track.samples) {
                auto f=parse(bytes.subspan(s.offset,s.size),prior?&*prior:nullptr);
                append({size_t(s.offset),s.size,f.sequence,f.rate,f.baseHz,f.phase,f.samples,
                        0,f.independent,f.sourceChange});
                prior=std::move(f);
            }
            edits=std::move(track.edits);
        }
        require(!index.empty() && (index.front().sync || recover),Error::unsupported);
        const auto head=firstToc(index.front());
        groupFrames(head);
        slotsPerUnit=head.internalSamples*fraction/64;
        require(related.empty() || fraction==1,Error::unsupported);
        auto base=hz;
        if (auto* music=std::get_if<Music>(&initial)) {
            highRate(*music,rate,head);
            music->externalClock();
        }
        if (!edits.empty()) {
            const auto length=duration;
            const auto multiple=hz/base;
            duration=0;
            for (auto& edit:edits) {
                auto source=edit.start*multiple,count=edit.length*multiple;
                require(edit.empty || (source<=length && count<=length-source),Error::container);
                segments.push_back({duration,source,count,edit.empty});
                duration+=count;
            }
        }
        work=std::make_unique<Cursor>(initial);
        if (w.headersOnly) {
            require(!recover && !w.skip && !w.drop && index.front().sync);
            if (auto* music=std::get_if<Music>(&initial)) {
                const auto& p=head.presentations.at(music->resolve(head));
                require(p.enabled && !p.groups.empty(),Error::unsupported);
                auto order=w.dsiStereo?detail::ChannelOrder(1):detail::dryOrder(head,p);
                width=order.size;
                mode=order.mode;
                active=w.dsiStereo?3u:detail::activeColumns(head,p,order);
            } else {
                auto& objects=std::get<ObjectProgram>(initial);
                objects.renderPresentation(head);
                width=objects.width;
                active=(1u<<width)-1;
            }
            require(width && width<=24 && duration,Error::unsupported);
            return;
        }
        if (!index.front().sync) {
            // Preserve the measured duration of dependent capture edges.
            // Only the next independent packet can establish the output width.
            while (work->next<index.size() && !index[work->next].sync) ++work->next;
            require(work->next<index.size(),Error::unsupported);
            step();
            checkpoint.reset();
            work=std::make_unique<Cursor>(initial);
            index.front().reset=true;
        }
        step();
        require(w.skip<=duration && w.drop<=duration-w.skip);
        first+=w.skip;
        duration-=w.skip+w.drop;
    }
    State(Bytes bytes,Decoder decoder,const Window& w,Bytes other):
        file(bytes),partner(other),initial(std::move(decoder)),recover(w.recover) {build(w);}
    State(const VAC4Reader& input,Decoder decoder,const Window& w):
        reader(input),initial(std::move(decoder)),recover(false) {build(w);}
    void step() {
        auto& c=*work;
        const auto& e=index[c.next];
        if (e.reset) c.waiting=true;
        // I 6.2.19. At a controlled splice retain the sample clock but
        // discard the previous source's synthesis and parameter histories.
        auto resume=c.waiting && e.sync && !e.splice;
        if (resume || e.splice) {c.decoder=initial;c.waiting=false;}
        if (!c.waiting) {
            try {
                auto decoded=std::visit([&](auto& d){
                    std::vector<float> a;
                    if (!related.empty()) {
                        const auto& u=related[c.next];
                        a=d.decodeJoined(std::array{packet(e),Bytes(partner).subspan(u.offset,u.size)});
                    } else if (fraction==1 && e.splice) {
                        auto payload=packet(e);
                        auto header=parse(payload);
                        header.phase=e.phase;
                        if (header.rate==3 || header.rate==8 || header.rate==11)
                            header.samples=ticks(header.rate,e.phase);
                        a=d.decodeParsed(payload,std::move(header));
                    } else if (fraction==1) a=d.decode(packet(e));
                    else {
                        auto [header,bytes]=assemble(c.next);
                        a=d.decodeParsed(bytes,std::move(header));
                    }
                    if (!width) width=d.channelCount();
                    require(width && width<=128 && width==d.channelCount() &&
                            d.sampleRate()==hz && a.size()==width*e.count,Error::unsupported);
                    return a;
                },c.decoder);
                if (auto* music=std::get_if<Music>(&c.decoder);
                    music && !music->playback && !music->reduced && !modeChanged) {
                    auto next=music->mixedWidth?std::optional(music->mixedMode):
                        music->previous->groups[music->group].audio[0].channelMode;
                    if (mode && mode!=next) modeChanged=true;
                    mode=next;
                }
                if (resume) for (size_t k=0;k<64*width;++k)
                    decoded[k]*=float(k/width)/63;
                c.pcm=std::move(decoded);
            } catch (Error error) {
                if (!recover || !c.next || error==Error::unsupported || error==Error::limit) throw;
                c.waiting=true;
            }
        }
        if (c.waiting) {
            require(width && (!c.next || c.pcm.size()>=width));
            std::array<float,128> last{};
            if (c.next) std::copy_n(c.pcm.end()-width,width,last.begin());
            c.pcm.assign(e.count*width,0);
            for (unsigned j=0;j<64;++j) for (unsigned i=0;i<width;++i)
                c.pcm[j*width+i]=last[i]*(float(63-j)/63);
        }
        c.concealed=c.waiting;
        ++c.next;
        // Save only a bounded, exact snapshot, including overlap and IIR memories.
        if (!approximate && (reader ? (c.next<index.size() && index[c.next].sync) : c.next%16==0)) {
            checkpoint.reset();
            checkpoint=std::make_unique<Cursor>(c);
        }
    }
    void seek(unsigned target) {
        warm=0;
        if (work->next>target+1) work=std::make_unique<Cursor>(initial);
        const Cursor* best=work.get();
        auto consider=[&](const std::unique_ptr<Cursor>& candidate) {
            if (candidate && candidate->next<=target+1 && candidate->next>best->next)
                best=candidate.get();
        };
        if (!approximate) {
            consider(checkpoint);
            for (const auto& anchor:anchors) consider(anchor);
        }
        if (best!=work.get()) work=std::make_unique<Cursor>(*best);
        // Ordinary independent packets retain filter histories. Only
        // a source splice can be entered with a fresh synthesis state.
        if (reader && work->next<=target) {
            for (unsigned i=target;i>work->next;--i) if (index[i].splice) {
                work=std::make_unique<Cursor>(initial);
                work->next=i;
                break;
            }
        }
        while (work->next<=target) {
            if (work->next<target) ++warm;
            step();
        }
    }
};
Timeline::Timeline(std::vector<uint8_t> bytes,Decoder decoder,Window w,std::vector<uint8_t> partner):
    media(std::move(bytes)),companion(std::move(partner)),options(w),
    state(std::make_unique<State>(media,std::move(decoder),options,companion)) {}
Timeline::Timeline(const VAC4Reader& reader,Decoder decoder,Window w):
    options(w),state(std::make_unique<State>(reader,std::move(decoder),w)) {}
Timeline::~Timeline()=default;
uint64_t Timeline::length() const {return state->duration;}
unsigned Timeline::sampleRate() const {return state->hz;}
unsigned Timeline::channelCount() const {return state->width;}
uint32_t Timeline::activeColumns() const {return state->active;}
unsigned Timeline::preroll() const {return state->warm;}
std::optional<unsigned> Timeline::channelMode() const {
    return state->modeChanged?std::nullopt:state->mode;
}
unsigned Timeline::startApproximate(uint64_t start,unsigned preroll) {
    auto& s=*state;
    require(start<s.duration,Error::limit);
    require(!s.recover,Error::unsupported);
    // Translate the edited sample clock before choosing an access unit.
    auto pos=start+s.first;
    if (!s.segments.empty()) {
        auto it=std::upper_bound(s.segments.begin(),s.segments.end(),pos,
            [](uint64_t t,const State::Segment& e){return t<e.at;});
        require(it!=s.segments.begin());
        --it;
        while (it!=s.segments.end() && it->empty) {pos=it->at+it->length;++it;}
        if (it==s.segments.end()) {
            s.work=std::make_unique<Cursor>(s.initial);
            s.approximate=true;
            return 0;
        }
        pos=it->source+(pos-it->at);
    }
    auto it=std::upper_bound(s.index.begin(),s.index.end(),pos,
        [](uint64_t t,const Entry& e){return t<e.start;});
    require(it!=s.index.begin());
    const auto target=unsigned(it-s.index.begin()-1);
    auto begin=target;
    // Ordinary independent units still have synthesis history. A splice
    // resets it, so never spend the settling budget on the previous source.
    while (begin && !s.index[begin].splice &&
           (target-begin<preroll || !s.index[begin].sync)) --begin;
    require(s.index[begin].sync,Error::unsupported);
    auto cursor=std::make_unique<Cursor>(s.initial);
    cursor->next=begin;
    auto origin=begin;
    while (origin && !s.index[origin].splice) --origin;
    const unsigned slots=(begin-origin)*s.slotsPerUnit;
    if (auto* music=std::get_if<Music>(&cursor->decoder)) music->decoder.estimateOrigin(slots);
    else std::get<ObjectProgram>(cursor->decoder).estimateOrigin(slots);
    s.work=std::move(cursor);
    s.approximate=true;
    return target-begin;
}
void Timeline::endApproximate() noexcept {
    if (state->approximate) {
        state->work.reset();
        state->approximate=false;
    }
}
unsigned Timeline::buildSeekIndex(unsigned points) {
    endApproximate();
    require(points<=8,Error::limit);
    auto& s=*state;
    const unsigned count=unsigned(s.index.size());
    const unsigned interval=(count+points)/(points+1);
    s.anchors.clear();
    if (points) {
        s.work=std::make_unique<Cursor>(s.initial);
        s.checkpoint.reset();
        // Copy the complete overlapping synthesis, resampler, metadata and
        // concealment state. The source may have long recursive histories.
        for (unsigned at=interval;at<count;at+=interval) {
            while (s.work->next<at) s.step();
            s.anchors.push_back(std::make_unique<Cursor>(*s.work));
        }
    }
    s.warm=0;
    return interval-1;
}
PreparedPcm Timeline::switchAt(Decoder decoder,uint64_t start,unsigned count) {
    // Resolve the new route from the beginning. Reusing a previous
    // presentation's overlap, gains or resampler would corrupt this cut.
    require(!state->reader,Error::unsupported);
    auto next=std::make_unique<State>(media,std::move(decoder),options,companion);
    require(next->hz==state->hz && next->duration==state->duration,Error::unsupported);
    auto result=prepareFrom(*next,start,count);
    state.swap(next);
    return result;
}
PreparedPcm Timeline::prepare(uint64_t start,unsigned count) {
    try { return prepareFrom(*state,start,count); }
    catch (...) {
        // A failed read can leave a partially advanced decoder. The next
        // explicit request replays from a known state, never a failed one.
        state->work.reset();
        throw;
    }
}
PreparedPcm Timeline::prepareFrom(State& s,uint64_t start,unsigned count) {
    require(start<=s.duration && count<=(1u<<24)/s.width,Error::limit);
    PreparedPcm result;
    s.warm=0;
    result.channels=s.width;
    count=unsigned(std::min(uint64_t(count),s.duration-start));
    if (!count) return result;
    if (!s.work) s.work=std::make_unique<Cursor>(s.initial);
    result.pcm.reserve(size_t(count)*s.width);
    auto read=[&](uint64_t pos,unsigned count) {
        auto at=std::upper_bound(s.index.begin(),s.index.end(),pos,
                                 [](uint64_t t,const Entry& e){return t<e.start;});
        require(at!=s.index.begin());
        unsigned target=unsigned(at-s.index.begin()-1);
        s.seek(target);
        while (count) {
            auto& entry=s.index[target];
            auto& c=*s.work;
            unsigned offset=unsigned(pos-entry.start);
            require(offset<entry.count);
            auto take=std::min(count,entry.count-offset);
            auto p=c.pcm.begin()+offset*s.width;
            result.pcm.insert(result.pcm.end(),p,p+take*s.width);
            if (c.concealed) result.lost+=take;
            count-=take;
            pos+=take;
            if (count) {
                require(++target<s.index.size());
                s.step();
            }
        }
    };
    auto pos=start+s.first;
    if (s.segments.empty()) read(pos,count);
    else {
        // Every nonempty edit points into the original media clock.
        // Preserve its preroll even after silence or a repeated range.
        auto at=std::upper_bound(s.segments.begin(),s.segments.end(),pos,
                                 [](uint64_t t,const State::Segment& e){return t<e.at;});
        require(at!=s.segments.begin());
        --at;
        while (count) {
            require(at!=s.segments.end() && pos>=at->at && pos-at->at<at->length);
            auto delta=pos-at->at;
            auto take=unsigned(std::min<uint64_t>(count,at->length-delta));
            if (at->empty) result.pcm.resize(result.pcm.size()+size_t(take)*s.width,0.f);
            else read(at->source+delta,take);
            count-=take;
            pos+=take;
            ++at;
        }
    }
    return result;
}
}
