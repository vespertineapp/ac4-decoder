#include "joint.hpp"
#include <numbers>
#include <cmath>
#include <algorithm>

namespace ac4 {
using detail::require;
namespace {
using C=std::complex<double>;
using Pair=std::array<C,2>;
Pair project(const Parameters& p,bool wide,bool core,C x,C s,C a,C b) {
    const double folded=std::hypot(p[4],p[6])*std::sqrt(.5);
    C rear=(p[2]+p[3])*s-folded*b;
    if (wide) return {(1-p[3])*x-std::hypot(p[6],p[5])*std::sqrt(.5)*a,rear};
    if (!core) return {((1+p[0])*x+p[1]*a)*.5,rear};
    C front=p[2]*x+std::hypot(p[4]+p[6],p[6]+p[5])*std::sqrt(.5)*a;
    return {front,x-front};
}
}
void JointChannelDecoder::applyCore(const AcplTables& plan,const JointControl& ctrl,
                                    std::span<QmfFrame> q,unsigned slots) {
    const unsigned groups=ctrl.wide?4:2;
    require(slots>=6 && slots<=32 && q.size()>=7 && ctrl.controls.size()==groups);
    bool first=previous.empty();
    require(first || (reduced && previous.size()==groups),Error::unsupported);
    reduced=true;
    previous.resize(groups);
    filters.resize(4);
    for (unsigned t=0;t<slots;++t) {
        constexpr double factor=2+std::numbers::sqrt2/2;
        for (unsigned i=0;i<5;++i) for (auto& x:q[i][t]) x*=factor;
        for (unsigned c=0;c<2;++c) {
            auto& x=q[c][t];
            auto& s=q[3+c][t];
            auto a=filters[c*2].process(plan,x,0);
            auto b=filters[c*2+1].process(plan,s,2);
            auto component=[&](unsigned g,unsigned k,unsigned i) {
                const auto& point=ctrl.controls[g];
                require(point.count==1 || point.count==2);
                const unsigned split=point.count==2?slots/2:slots;
                unsigned j=point.count==2 && t>=(point.steep?point.times[1]:split);
                double mix=point.steep?double(t>=point.times[j]):
                    j?double(t+1-split)/(slots-split):double(t+1)/split;
                auto value=[&](const AcplSet& set,bool mode) {
                    return project(set[k],ctrl.wide,mode,x[k],s[k],a[k],b[k])[i];
                };
                C left=j?value(point.values[0],ctrl.core):first?C{}:value(previous[g],core);
                return left+mix*(value(point.values[j],ctrl.core)-left);
            };
            for (unsigned k=0;k<64;++k) {
                // II 5.6.3.5.3. Front and rear rows may have different grids.
                // Each endpoint sums to x+s, including the height component.
                const C front=component(c,k,0),side=component(ctrl.wide?c+2:c,k,1);
                auto contribution=[&](unsigned g) {
                    if (!first) return 1.;
                    const auto& p=ctrl.controls[g];
                    return p.steep?double(t>=p.times[0]):
                        std::min(1.,double(t+1)/(p.count==2?slots/2:slots));
                };
                q[5+c][t][k]=contribution(c)*x[k]+contribution(ctrl.wide?c+2:c)*s[k]-front-side;
                x[k]=front;
                s[k]=side;
            }
        }
    }
    for (unsigned g=0;g<groups;++g) previous[g]=ctrl.controls[g].values[ctrl.controls[g].count-1];
    core=ctrl.core;
}
}
