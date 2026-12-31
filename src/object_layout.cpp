#include "bits.hpp"
namespace ac4 {
using detail::require;
std::vector<ObjectTrack> objectLayout(const Group& group,bool core) {
    std::vector<ObjectTrack> tracks;
    const Assignment* map=nullptr;
    unsigned next=0;
    auto complete=[&] {require(!map || next==map->speakers.size());};
    for (unsigned i=0;i<group.audio.size();++i) {
        const auto& a=group.audio[i];
        bool coupled=a.kind==Kind::ajoc;
        require(a.kind!=Kind::channel && !a.layout.reserved,Error::unsupported);
        auto& layout=coupled && core?a.core:a.layout;
        if (!layout.continuation) {
            complete();
            map=&layout;
            next=0;
        } else require(map && layout.bed==map->bed && (map->bed || map->isf));
        auto n=coupled?(core?a.downmix:a.upmix)+a.lfe:a.objects;
        require(n && n<=128-tracks.size(),Error::limit);
        if (coupled || (!map->bed && !map->isf)) {
            if (a.lfe) tracks.push_back({Anchor::Lfe,i,0,0,{},coupled});
            for (unsigned j=a.lfe;j<n;++j) {
                auto anchor=next<map->speakers.size()?map->speakers[next]:Anchor::Dynamic;
                tracks.push_back({anchor,i,j,next,anchor==Anchor::Isf?map->isf:std::nullopt,coupled});
                if (anchor!=Anchor::Dynamic) ++next;
            }
        } else {
            bool hasLow=a.lfe;
            if (layout.continuation && i && map->bed) {
                for (unsigned j=next;j<map->speakers.size();++j)
                    if (map->speakers[j]==Anchor::Lfe2) {hasLow=true;++n;break;}
            }
            require(n<=map->speakers.size()-next && n<=128-tracks.size());
            unsigned signal=hasLow,low=0;
            for (unsigned j=0;j<n;++j,++next) {
                auto anchor=map->speakers[next];
                const bool bass=anchor==Anchor::Lfe || anchor==Anchor::Lfe2;
                low+=bass;
                tracks.push_back({anchor,i,bass?0:signal++,next,map->isf,false});
            }
            require(low==hasLow && signal==n);
        }
    }
    complete();
    require(!tracks.empty());
    return tracks;
}
}
