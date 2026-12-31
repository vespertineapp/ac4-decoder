#include "dialogue.hpp"
#include <algorithm>
#include <cmath>

namespace ac4 {
using detail::require;
// II 5.8.2.1–2. Smooth rows interpolate endpoint products, while
// steep coefficient changes sample the ongoing dialogue ramp.
void DialogueSynthesis::applyCore(const DialogueFrame& d,std::span<QmfFrame> q,unsigned slots,
                                  double db,const CoreDialogue& front) {
    require(q.size()>=3 && front.input.size()==3 && slots>=2 && slots<=32);
    require(db>=0 && db<=12 && d.count<=3 && d.maximum<=12 && d.bands<=64 && !d.share);
    for (unsigned i=0;i<d.count;++i) require(d.route[i]<3);
    for (const auto& grid:front.grid) {
        require(grid.count==1 || grid.count==2);
        if (grid.steep) for (unsigned j=0;j<grid.count;++j)
            require(grid.times[j]<slots && (!j || grid.times[0]<grid.times[j]));
    }
    double gain=std::pow(10.,std::min(db,double(d.maximum))/20)-1;
    for (unsigned k=0;k<64;++k) {
        const auto dst=targetMatrix(d,k,gain);
        for (unsigned c=0;c<3;++c) {
            const auto* grid=c<2?&front.grid[c]:nullptr;
            const auto old=grid?weights[c][k]:1.;
            const auto first=grid?grid->values[0][k]:1.;
            const auto final=grid?grid->values[grid->count-1][k]:1.;
            require(std::abs(first)<=8 && std::abs(final)<=8);
            const auto half=slots/2;
            for (unsigned t=0;t<slots;++t) for (unsigned i=0;i<3;++i) {
                double a=last[k].a[i][c],b=dst.a[i][c],mix;
                const double u=double(t+1)/slots;
                if (grid && grid->steep) {
                    auto factor=t<grid->times[0]?old:
                        grid->count==2 && t>=grid->times[1]?final:first;
                    mix=factor*std::lerp(a,b,u);
                } else if (grid && grid->count==2) {
                    double mid=first*std::lerp(a,b,double(half)/slots);
                    mix=t<half?std::lerp(old*a,mid,double(t+1)/half):
                        std::lerp(mid,final*b,double(t+1-half)/(slots-half));
                } else mix=std::lerp(old*a,final*b,u);
                q[i][t][k]+=mix*front.input[c][t][k];
            }
            if (grid) weights[c][k]=final;
        }
        last[k]=dst;
    }
}
}
