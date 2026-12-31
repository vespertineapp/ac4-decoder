#include "joint.hpp"
#include <algorithm>
#include <cmath>

namespace ac4 {
using namespace detail;
JointControl JointChannelReader::read(const AcplTables& plan,Bytes bytes,size_t at,bool wide,unsigned slots) {
    require(slots>=6 && slots<=32);
    Bits b(bytes);
    b.skip(at);
    JointControl result;
    result.wide=wide;
    const bool fixed=b.flag();
    const auto bandId=b.get(2);
    const auto n=plan.map[63][bandId]+1;
    result.core=!wide && b.flag();
    const bool frontQuant=b.flag(),backQuant=b.flag();
    const unsigned sets=wide?4:2;
    require(!channels || channels==sets);
    result.controls.resize(sets);
    for (auto& c:result.controls) {
        c.steep=b.flag();
        c.count=b.get(1)+1;
        if (c.steep) for (unsigned j=0;j<c.count;++j) {
            c.times[j]=b.get(5);
            require(c.times[j]<slots && (!j || c.times[j]>c.times[j-1]));
        }
    }
    for (unsigned type=wide?2:0;type<4;++type) {
        const unsigned size=type<2?1:type==2?2:3;
        for (unsigned group=0;group<sets;++group) {
            auto& c=result.controls[group];
            const bool coarse=(wide?group<2:type<2)?frontQuant:backQuant;
            for (unsigned r=0;r<size;++r) {
                const auto param=type<2?type:(type==2?2:4)+r;
                auto& past=prior[group][param];
                const auto tree=3*(2*type+coarse);
                for (unsigned j=0;j<c.count;++j) {
                    const bool temporal=!fixed && b.flag();
                    require(!temporal || channels || j);
                    int value=0;
                    for (unsigned i=0;i<n;++i) {
                        const auto role=temporal?2:i?1:0;
                        const auto& book=type<2?plan.books[tree+role]:plan.joint[tree+role-12];
                        value=(temporal?past[i]:value)+book.read(b,role>0);
                        const int max=(type==0?32:type==1?8:type==2?22:40)>>coarse;
                        require(value>=0 && value<=max);
                        past[i]=value;
                        for (unsigned k=0;k<64;++k) if (plan.map[k][bandId]==i)
                            c.values[j][k][param]=value;
                    }
                }
            }
        }
    }
    for (unsigned group=0;group<sets;++group) {
        auto& c=result.controls[group];
        const bool coarse=wide && group<2?frontQuant:backQuant;
        for (unsigned j=0;j<c.count;++j) for (auto& v:c.values[j]) {
            if (!wide) {
                const auto a=unsigned(v[0]),d=unsigned(v[1]);
                v[0]=plan.alpha[frontQuant][a];
                v[1]=plan.beta[frontQuant][d][plan.scale[frontQuant][a]];
            }
            for (unsigned i=2;i<7;++i) v[i]=v[i]*(coarse?.2:.1)-(i<4?.6:2.);
        }
    }
    channels=sets;
    result.endBit=b.position();
    return result;
}

namespace {
using C=std::complex<double>;
using Mix=std::array<C,5>;
// Each endpoint defines a linear operator on the current input sample.
// Blend their outputs to interpolate all derived coefficients together.
Mix render(const Parameters& p,bool wide,bool core,C x,C s,C a,C b,C c) {
    const auto triple=[&](C input,C u,C v) {
        const C left=(p[4]*u+p[6]*v)/std::sqrt(2.);
        const C right=(p[6]*u+p[5]*v)/std::sqrt(2.);
        return std::array<C,3>{p[2]*input+left+right,p[3]*input-right,
                               (1-p[2]-p[3])*input-left};
    };
    auto pair=[&](C input,C wet) {
        auto delta=p[0]*input+p[1]*wet;
        return std::array<C,2>{.5*(input+delta),.5*(input-delta)};
    };
    if (wide) {
        auto v=triple(x,a,b);
        return {v[0],v[1],v[2],0,0};
    }
    if (core) {
        auto v=triple(x,a,b);
        auto y=pair(s,c);
        return {v[0],v[1],v[2],y[0],y[1]};
    }
    auto v=triple(s,b,c);
    auto y=pair(x,a);
    return {y[0],v[0],v[1],y[1],v[2]};
}
}

void JointChannelDecoder::apply(const AcplTables& plan,const JointControl& ctrl,
                                std::span<QmfFrame> q,unsigned slots) {
    const unsigned n=ctrl.wide?4:2;
    require(!reduced && ctrl.controls.size()==n && q.size()>=(ctrl.wide?13u:11u) && slots>=6 && slots<=32);
    require(previous.empty() || previous.size()==n);
    const bool initial=previous.empty();
    if (initial) core=ctrl.core;
    previous.resize(n);
    filters.resize(ctrl.wide?8:6);
    const double root=std::sqrt(2.),scale=2+1/root;
    for (unsigned t=0;t<slots;++t) {
        for (unsigned k=0;k<5;++k) for (auto& x:q[k][t]) x*=scale;
        for (unsigned group=0;group<n;++group) {
            const auto& control=ctrl.controls[group];
            require(control.count==1 || control.count==2);
            const unsigned side=group%2;
            const auto& x=q[side+(group>=2?3:0)][t];
            const auto& s=q[3+side][t];
            const unsigned index=group*(ctrl.wide?2:3);
            auto a=filters[index].process(plan,x,group>=2?1:0);
            QmfSlot secondary=x;
            if (!ctrl.wide) {
                const double g=std::lerp(double(!core),double(!ctrl.core),double(t+1)/slots);
                for (unsigned k=0;k<64;++k) secondary[k]+=g*(s[k]-x[k]);
            }
            auto b=filters[index+1].process(plan,secondary,2);
            QmfSlot c{};
            if (!ctrl.wide) c=filters[index+2].process(plan,s,1);
            const bool both=control.count==2;
            const unsigned split=both?slots/2:slots;
            const unsigned j=both && t>=(control.steep?control.times[1]:split);
            const double blend=control.steep ? double(t>=control.times[j]) :
                j ? double(t+1-split)/(slots-split) : double(t+1)/split;
            for (unsigned k=0;k<64;++k) {
                auto mapped=[&](const Parameters& p,bool mode) {
                    return render(p,ctrl.wide,mode,x[k],s[k],a[k],b[k],c[k]);
                };
                auto left=j ? mapped(control.values[0][k],ctrl.core) :
                         initial ? Mix{} : mapped(previous[group][k],core);
                auto right=mapped(control.values[j][k],ctrl.core);
                auto assign=[&](unsigned base,unsigned i,double gain) {
                    q[base+side][t][k]=gain*(left[i]+blend*(right[i]-left[i]));
                };
                if (!ctrl.wide) {
                    assign(0,0,1); assign(3,1,root); assign(7,2,root);
                    assign(5,3,root); assign(9,4,root);
                } else if (group<2) {
                    assign(11,0,1); assign(5,1,root); assign(0,2,1);
                } else {
                    assign(3,0,root); assign(7,1,root); assign(9,2,root);
                }
            }
        }
    }
    for (unsigned g=0;g<n;++g) previous[g]=ctrl.controls[g].values[ctrl.controls[g].count-1];
    core=ctrl.core;
}
}
