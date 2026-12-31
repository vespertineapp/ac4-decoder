#include "oamd.hpp"
#include <algorithm>
namespace ac4 {
using detail::require;
void OamdReader::applyAlternatives(detail::Bits& b,std::span<const ObjectTrack> tracks,
                                   ObjectUpdates& updates,ObjectChoice selected) {
    require(!tracks.empty() && tracks.size()<=128);
    const bool disabled=b.flag();
    const auto category=b.extended(2);
    const auto n=detail::limited(b.extended(2),64);
    alternatives.resize(n);
    for (auto& set:alternatives) {
        const bool keep=b.flag();
        if (!keep) {
            const bool common=tracks.front().isf.has_value() || b.flag();
            set.assign(tracks.size(),{});
            for (unsigned j=0;j<(common?1u:tracks.size());++j) {
                auto& value=set[j];
                if (b.flag()) {
                    const auto code=b.get(6);
                    value.gain=code==63?-std::numeric_limits<double>::infinity():14.-code;
                }
                if (tracks[j].anchor==Anchor::Dynamic && b.flag()) {
                    double x=std::min(62u,b.get(6)),y=std::min(62u,b.get(6));
                    int sign=b.flag()?1:-1;
                    value.position=std::array<double,3>{x/62,y/62,sign*int(b.get(4))/15.};
                }
            }
            if (common) std::fill(set.begin()+1,set.end(),set[0]);
        }
        require(set.size()==tracks.size());
        if (!b.flag()) continue;
        auto extra=b.take((1+b.variable(2,detail::frameLimit-1))*8);
        if (keep) continue;
        for (unsigned i=0;i<tracks.size();++i) if (tracks[i].anchor==Anchor::Dynamic && extra.flag()) {
            const auto mask=extra.get(3);
            for (unsigned axis=0;axis<3;++axis) if (mask&(4>>axis)) {
                int sign=extra.flag()?-1:1;
                int delta=sign*(1+int(extra.get(1)));
                if (!set[i].position) continue;
                auto& v=(*set[i].position)[axis];
                if (axis==2) v=std::clamp(v+delta/75.,-1.,1.);
                else v=std::clamp(v+delta/310.,0.,1.);
            }
        }
    }
    require(selected.index<=n);
    for (auto& block:updates.blocks) for (unsigned i=0;i<tracks.size();++i) {
        auto& props=block.objects[i];
        props.active&=selected.active;
        props.category=category;
        props.noDucking=disabled;
        if (!selected.index) continue;
        const auto& value=alternatives[selected.index-1][i];
        if (value.gain) props.gainDb=*value.gain;
        if (value.position && tracks[i].anchor==Anchor::Dynamic) {
            auto p=*value.position;
            props.x=p[0];props.y=p[1];props.z=p[2];
        }
    }
}
}
