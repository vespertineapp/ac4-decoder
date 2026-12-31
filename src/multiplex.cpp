#include "timeline.hpp"
#include "toc.hpp"
#include "emdf.hpp"
#include <algorithm>
namespace ac4 {
using namespace detail;
namespace {
bool matching(const Audio& a,const Audio& b) {
    return a.kind==b.kind && a.channelMode==b.channelMode && a.version==b.version &&
        a.presence==b.presence && a.sampleMultiplier==b.sampleMultiplier &&
        a.lfe==b.lfe && a.additionalBase==b.additionalBase && a.staticDownmix==b.staticDownmix &&
        a.downmix==b.downmix && a.upmix==b.upmix && a.objects==b.objects &&
        a.layout==b.layout && a.core==b.core;
}
const Presentation& counterpart(const Frame& f,const Presentation& main,unsigned position) {
    // II 5.1.2 leaves stream discovery to the surrounding system. If
    // no ID was transmitted require the same slot in the declared set.
    std::optional<unsigned> found;
    for (unsigned i=0;i<f.presentations.size();++i) {
        const auto& p=f.presentations[i];
        if (!p.enabled || main.id!=p.id || (!main.id && position!=i)) continue;
        require(!found);
        found=i;
    }
    require(found.has_value());
    const auto& p=f.presentations[*found];
    require(p.version==main.version && p.multiPID && p.metadata && p.config==main.config &&
            p.factor==main.factor && p.fraction==main.fraction && p.compatibility==main.compatibility &&
            p.preVirtualized==main.preVirtualized && p.alternative==main.alternative &&
            p.groups.size()==main.groups.size() && p.independent==main.independent);
    return p;
}
void checkCount(std::span<const Bytes> frames) {
    require(frames.size()>=2 && frames.size()<=16,Error::limit);
    size_t budget=frameLimit;
    for (auto x:frames) {
        require(x.size()<=budget,Error::limit);
        budget-=x.size();
    }
}
std::vector<uint8_t> collate(std::span<const Bytes> frames,Frame& f,unsigned position) {
    auto& main=f.presentations[position];
    require(f.version==2 && main.multiPID && main.enabled && main.metadata && main.version==1 &&
            main.fraction==1 && main.factor==1 && main.groups.size()<=16,Error::unsupported);
    std::vector<bool> seen(f.groups.size());
    for (auto id:main.groups) {
        require(!seen[id]);
        seen[id]=true;
    }
    std::vector<uint8_t> output(frames.front().begin(),frames.front().end());
    auto& streams=f.streams;
    for (auto raw:frames.subspan(1)) {
        auto next=parse(raw);
        require(f.version==next.version && f.rate==next.rate && f.baseHz==next.baseHz &&
                f.sequence==next.sequence && f.independent==next.independent &&
                f.program==next.program && f.uuid==next.uuid);
        auto& p=counterpart(next,main,position);
        require(next.streams.size()<=maxStreams-streams.size(),Error::limit);
        validateAuxiliary(raw,next,p);
        auto offset=unsigned(output.size());
        auto base=unsigned(streams.size());
        // Keep each donor TOC in the owned bytes. A-JOC common data
        // may refer to bits in that TOC rather than an indexed payload.
        output.insert(output.end(),raw.begin(),raw.end());
        for (auto s:next.streams) streams.push_back({s.offset+offset,s.size});
        auto& md=streams[*main.metadata];
        auto copy=streams[base+*p.metadata];
        if (!md.size) md=copy;
        else if (copy.size) {
            require(copy.size==md.size && std::equal(output.begin()+md.offset,
                output.begin()+md.offset+md.size,output.begin()+copy.offset));
        }
        bool provided=false;
        std::vector<bool> used(next.groups.size());
        for (unsigned i=0;i<p.groups.size();++i) {
            auto& dst=f.groups[main.groups[i]];
            require(!used[p.groups[i]]);
            used[p.groups[i]]=true;
            auto& src=next.groups[p.groups[i]];
            require(dst.hsf==src.hsf && dst.audio.size()==src.audio.size() &&
                    dst.classifier==src.classifier && dst.serialized==src.serialized &&
                    (dst.serialized || dst.language==src.language));
            for (unsigned j=0;j<src.audio.size();++j) require(matching(dst.audio[j],src.audio[j]));
            if (!src.present) continue;
            require(!dst.present);
            provided=true;
            if (src.oamd) {
                require(src.oamd!=p.metadata);
                *src.oamd+=base;
            }
            for (auto& a:src.audio) {
                require(a.index && a.index!=p.metadata && a.hsfIndex!=p.metadata);
                *a.index+=base;
                if (a.hsfIndex) *a.hsfIndex+=base;
                if (a.commonBit) *a.commonBit+=offset*8;
            }
            dst=std::move(src);
        }
        require(provided);
    }
    for (auto id:main.groups) require(f.groups[id].present);
    main.multiPID=false;
    validateReferences(f);
    return output;
}
}
std::vector<float> Music::decodeJoined(std::span<const Bytes> frames) {
    checkCount(frames);
    auto f=parse(frames.front(),previous?&*previous:nullptr);
    auto raw=collate(frames,f,resolve(f));
    return decodeParsed(raw,std::move(f));
}
std::vector<float> ObjectProgram::decodeJoined(std::span<const Bytes> frames) {
    require(complete,Error::unsupported);
    checkCount(frames);
    auto f=parse(frames.front(),previous?&*previous:nullptr);
    auto raw=collate(frames,f,position(f));
    return decodeParsed(raw,std::move(f));
}
}
