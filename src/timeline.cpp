#include "timeline.hpp"
#include "packet_reader.hpp"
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
    // Previous entry points at the start of each page. Avoid walking a
    // whole recording to determine the origin of the preview noise phase.
    static constexpr unsigned page=256;
    struct Access {unsigned sync{},splice{};};
    std::vector<Access> access;
    unsigned preceding(unsigned target,bool splice) const {
        const auto start=target/page*page;
        for (auto i=target;i>start;--i)
            if (splice?index[i].splice:index[i].sync) return i;
        const auto& a=access[target/page];
        return splice?a.splice:a.sync;
    }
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
        detail::PacketReader(*reader).fetch(offset,dest);
    }
    Bytes packet(const Entry& e,unsigned slot=0) {
        if (!reader) return file.subspan(e.offset,e.size);
        return detail::PacketReader(*reader).payload({e.offset,e.size,bool(e.crc),bool(e.extended)},
                                                      storage.at(slot));
    }
    Frame firstToc(const Entry& entry) {
        if (!reader) return parse(packet(entry));
        return detail::PacketReader(*reader).toc(entry.offset,entry.size);
    }
    template<class Append>
    void scanReader(Append append) {
        detail::PacketReader packets(*reader);
        std::optional<Frame> previous;
        while (auto packet=packets.next()) {
            const auto [offset,size,crc,extended]=*packet;
            std::array<uint8_t,3> prefix{};
            fetch(offset,prefix);
            auto f=detail::readClock(prefix,previous?&*previous:nullptr);
            require(offset<=SIZE_MAX,Error::limit);
            append(AccessUnit{size_t(offset),size,f.sequence,f.rate,f.baseHz,f.phase,
                              f.samples,0,f.independent,f.sourceChange});
            index.back().crc=crc;
            index.back().extended=extended;
            previous=std::move(f);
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
    unsigned learnInterval{};
    VAC4Progress stats{};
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
        if (reader && !w.readerMP4) {
            if (w.dsiStereo) {
                auto* music=std::get_if<Music>(&initial);
                require(music && reader->dac4 && reader->dac4_bytes,Error::stereoDescription);
                music->selectDsiStereo(dac4(Bytes(reader->dac4,reader->dac4_bytes)));
            }
            scanReader(append);
        } else if (!reader && (w.forceRaw || rawPrefix(bytes))) {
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
            auto track=reader?movieReader(*reader,w.sync):movie(bytes,w.sync);
            if (w.dsiStereo) {
                auto* music=std::get_if<Music>(&initial);
                require(music,Error::unsupported);
                music->selectDsiStereo(track.info);
            }
            for (const auto& s:track.samples) {
                require(s.offset<=SIZE_MAX,Error::limit);
                append({size_t(s.offset),s.size,s.sequence,track.info.rate,track.info.baseHz,
                        s.phase,s.samples,0,s.independent,s.sourceChange});
            }
            edits=std::move(track.edits);
        }
        require(!index.empty() && (index.front().sync || recover),Error::unsupported);
        const auto head=firstToc(index.front());
        groupFrames(head);
        access.reserve((index.size()+page-1)/page);
        Access last;
        for (unsigned i=0;i<index.size();++i) {
            if (index[i].sync) last.sync=i;
            if (index[i].splice) last.splice=i;
            if (i%page==0) access.push_back(last);
        }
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
        require(w.seekPoints<=8,Error::limit);
        if (w.seekPoints) {
            learnInterval=(unsigned(index.size())+w.seekPoints)/(w.seekPoints+1);
            anchors.resize((index.size()-1)/learnInterval);
        }
        work=std::make_unique<Cursor>(initial);
        if (w.headersOnly) {
            require(!recover && !w.skip && !w.drop && index.front().sync);
            if (auto* music=std::get_if<Music>(&initial)) {
                const auto& p=head.presentations.at(music->resolve(head));
                require(p.enabled && !p.groups.empty(),Error::unsupported);
                auto order=w.dsiStereo?detail::ChannelOrder(1):detail::dryOrder(head,p);
                if (music->foldsToStereo()) {
                    require(order.mode!=15,Error::unsupported);
                    order=detail::ChannelOrder(1);
                }
                width=order.size;
                mode=order.mode;
                active=(w.dsiStereo || music->foldsToStereo())?3u:detail::activeColumns(head,p,order);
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
    State(Bytes bytes,Decoder&& decoder,const Window& w,Bytes other):
        file(bytes),partner(other),initial(std::move(decoder)),recover(w.recover) {build(w);}
    State(const VAC4Reader& input,Decoder&& decoder,const Window& w):
        reader(input),initial(std::move(decoder)),recover(false) {
        const auto status=detail::validateReader(&input,w.readerMP4?VAC4_MP4:VAC4_STREAM);
        require(status==VAC4_OK,status==VAC4_LIMIT?Error::limit:Error::malformed);
        build(w);
    }
    void step(bool replay=false) {
        auto& c=*work;
        const auto& e=index[c.next];
        const auto next=c.next+1;
        const bool learn=!approximate && learnInterval && next<index.size() && next%learnInterval==0
                         && !anchors[next/learnInterval-1];
        // Recovery can fade from the last PCM value. Every saved state
        // needs real PCM too, including a target inside its preceding unit.
        const bool discard=replay && !recover && !learn;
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
                        a=d.decodeParsed(payload,std::move(header),discard);
                    } else if (fraction==1) {
                        auto payload=packet(e);
                        auto header=parse(payload,d.previous?&*d.previous:nullptr);
                        a=d.decodeParsed(payload,std::move(header),discard);
                    } else {
                        auto [header,bytes]=assemble(c.next);
                        a=d.decodeParsed(bytes,std::move(header),discard);
                    }
                    if (!width) width=d.channelCount();
                    require(width && width<=128 && width==d.channelCount() &&
                            d.sampleRate()==hz && a.size()==width*e.count,Error::unsupported);
                    return a;
                },c.decoder);
                if (auto* music=std::get_if<Music>(&c.decoder);
                    music && music->preservesLayout() && !music->reduced && !modeChanged) {
                    auto next=music->mixedWidth?std::optional(music->mixedMode):
                        music->previous->groups[music->group].audio[0].channelMode;
                    // A host may compact sparse carriers once at open. Never
                    // route a later splice into a column it has discarded.
                    if (active) {
                        require(next && mode==next,Error::unsupported);
                        require(detail::activeColumns(*music->previous,music->presentation(),
                                detail::ChannelOrder(*next))==active,Error::unsupported);
                    }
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
        ++stats.units_decoded;
        // Checkpoints include the previous unit's PCM so an exact cut
        // inside it can be satisfied without reading any later samples.
        if (learn) {
            anchors[next/learnInterval-1]=std::make_unique<Cursor>(c);
            ++stats.points_saved;
        }
        // During a jump save only the requested unit, once. Keep it through
        // the rest of this refill so a preview cannot displace the cut.
        if (!replay && !approximate && !warm &&
            (reader ? (next<index.size() && index[next].sync) : next%16==0))
            checkpoint=std::make_unique<Cursor>(c);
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
        if (best!=work.get()) {
            work=std::make_unique<Cursor>(*best);
            if (best!=checkpoint.get()) ++stats.cache_hits;
        }
        // Ordinary independent packets retain filter histories. Only
        // a source splice can be entered with a fresh synthesis state.
        if (!recover && work->next<target) {
            const auto splice=preceding(target,true);
            if (splice>work->next) work->next=splice; // step resets the decoder
        }
        while (work->next<target) {
            ++warm;
            step(true);
        }
        if (work->next==target) {
            step();
            if (warm && !approximate) checkpoint=std::make_unique<Cursor>(*work);
        }
    }
};
Timeline::Timeline(std::vector<uint8_t> bytes,Decoder decoder,Window w,std::vector<uint8_t> partner):
    media(std::move(bytes)),companion(std::move(partner)),options(w),
    state(std::make_unique<State>(media,std::move(decoder),options,companion)) {}
Timeline::Timeline(const VAC4Reader& reader,Decoder decoder,Window w):
    options(w),state(std::make_unique<State>(reader,std::move(decoder),w)) {}
Timeline::~Timeline()=default;
VAC4Progress Timeline::progress() const noexcept {
    auto progress=state->stats;
    progress.approximate=state->approximate;
    return progress;
}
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
    // A splice resets the history, so never spend the settling budget
    // on the previous source. Clamp before subtracting an arbitrary request.
    const auto origin=s.preceding(target,true);
    const auto begin=s.preceding(target-std::min(target-origin,preroll),false);
    require(s.index[begin].sync,Error::unsupported);
    auto cursor=std::make_unique<Cursor>(s.initial);
    cursor->next=begin;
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
    s.learnInterval=0;
    s.stats.points_saved=0;
    s.anchors.clear();
    if (points) {
        s.work=std::make_unique<Cursor>(s.initial);
        s.checkpoint.reset();
        // Copy the complete overlapping synthesis, resampler, metadata and
        // concealment state. The source may have long recursive histories.
        try {
            for (unsigned at=interval;at<count;at+=interval) {
                while (s.work->next<at) s.step(s.work->next+1<at);
                s.anchors.push_back(std::make_unique<Cursor>(*s.work));
                ++s.stats.points_saved;
            }
        } catch (...) {
            // A failed packet may follow a unit whose output was discarded.
            // Only completed snapshots are safe starting points for a retry.
            s.work.reset();
            throw;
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
