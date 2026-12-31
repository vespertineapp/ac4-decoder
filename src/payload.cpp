#include "payload.hpp"
#include "toc.hpp"
#include <algorithm>

namespace ac4 {
using namespace detail;

Payload split(Bytes substream) {
    Bits b(substream);
    unsigned n = b.get(15);
    if (b.flag()) n += b.variable(7,frameLimit>>15) << 15;
    // Each extra digit and its continuation flag together occupy exactly one byte.
    const auto start = unsigned(b.position()/8);
    require(n <= substream.size()-start,Error::truncated);
    return {{start,n},{start+n,unsigned(substream.size()-start-n)}};
}

namespace {
std::vector<unsigned> selected(const Frame& f, const Presentation& p) {
    std::vector<bool> used(f.streams.size());
    if (p.metadata) used[*p.metadata] = true;
    for (auto id : p.emdf) used[id] = true;
    for (auto id : p.groups) {
        const auto& g = f.groups[id];
        require(g.present,Error::unsupported);
        if (g.oamd) used[*g.oamd] = true;
        for (const auto& audio : g.audio) {
            require(audio.index.has_value());
            for (unsigned i=0; i<p.factor; ++i) used[*audio.index+i] = true;
            if (audio.hsfIndex) used[*audio.hsfIndex] = true;
        }
    }
    std::vector<unsigned> result;
    for (unsigned i=0; i<used.size(); ++i) if (used[i]) result.push_back(i);
    return result;
}

unsigned audioRate(unsigned rate, unsigned fraction) {
    if (fraction == 1) return rate;
    if (fraction == 4) {
        require(rate >= 10 && rate <= 12);
        return rate-8;
    }
    require(fraction == 2 && rate >= 5 && rate <= 12);
    return rate < 10 ? rate-5 : rate-3;
}

}
bool detail::sameRoute(const Frame& a, const Frame& b, unsigned id) {
    if (id>=a.presentations.size() || id>=b.presentations.size()) return false;
    const auto& x=a.presentations[id];
    const auto& y=b.presentations[id];
    if (a.version!=b.version || a.program!=b.program || a.uuid!=b.uuid ||
        a.rate!=b.rate || a.baseHz!=b.baseHz || a.streams.size()!=b.streams.size() ||
        x.groups!=y.groups || x.metadata!=y.metadata || x.id!=y.id || x.config!=y.config ||
        x.factor!=y.factor || x.fraction!=y.fraction || x.version!=y.version ||
        x.enabled!=y.enabled || x.multiPID!=y.multiPID || x.compatibility!=y.compatibility ||
        x.preVirtualized!=y.preVirtualized || x.alternative!=y.alternative || x.emdf!=y.emdf) return false;
    for (auto i : x.groups) {
        const auto& u=a.groups[i];
        const auto& v=b.groups[i];
        if (u.present!=v.present || u.hsf!=v.hsf || u.oamd!=v.oamd || u.classifier!=v.classifier ||
            u.audio.size()!=v.audio.size()) return false;
        for (size_t j=0; j<u.audio.size(); ++j) {
            const auto& left=u.audio[j];
            const auto& right=v.audio[j];
            if (left.kind!=right.kind || left.index!=right.index || left.hsfIndex!=right.hsfIndex ||
                left.additionalBase!=right.additionalBase || left.presence!=right.presence ||
                left.channelMode!=right.channelMode || left.version!=right.version ||
                left.sampleMultiplier!=right.sampleMultiplier || left.lfe!=right.lfe ||
                left.downmix!=right.downmix || left.upmix!=right.upmix ||
                left.layout!=right.layout || left.core!=right.core ||
                left.objects!=right.objects || left.staticDownmix!=right.staticDownmix) return false;
        }
    }
    return true;
}

Unit assemble(std::span<const Bytes> raw, unsigned presentation) {
    require(raw.size()==1 || raw.size()==2 || raw.size()==4);
    Unit unit;
    Frame first;
    unsigned budget=frameLimit;
    for (unsigned i=0; i<raw.size(); ++i) {
        auto f=parse(raw[i]);
        require(presentation < f.presentations.size());
        auto& p=f.presentations[presentation];
        require(p.enabled && p.fraction == raw.size() && f.sequence%p.fraction == i);
        if (!i) {
            unit.audioRateIndex=audioRate(f.rate,p.fraction);
            for (auto index : selected(f,p)) unit.parts.push_back({index,{}});
        } else {
            const auto seq=first.sequence+i;
            require(f.sequence == (seq>1020 ? seq-1020 : seq));
            require(sameRoute(first,f,presentation));
        }
        for (auto& part : unit.parts) {
            const auto slice=f.streams[part.index];
            if (i && part.index == p.metadata) require(!slice.size);
            require(slice.size <= budget,Error::limit);
            budget -= slice.size;
            auto bytes=raw[i].subspan(slice.offset,slice.size);
            part.data.insert(part.data.end(),bytes.begin(),bytes.end());
        }
        if (!i) first=std::move(f);
    }
    return unit;
}
}
