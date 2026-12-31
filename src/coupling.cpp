#include "coupling.hpp"
#include <algorithm>
#include <bit>
#include <cmath>

namespace ac4 {
using namespace detail;
AcplTables::AcplTables(Bytes data) {
    require(data.size()==packSize);
    Bits b(data);
    for (auto& tree:books) tree.init(b);
    for (auto& band:map) for (auto& x:band) {
        x=b.get(8);
        require(x<15);
    }
    auto scalar=[&] {
        const uint64_t hi=b.get(32);
        const auto x=std::bit_cast<double>((hi<<32)|b.get(32));
        require(std::abs(x)<=4);
        return x;
    };
    for (auto& r:region) {
        r.end=b.get(8);
        r.lag=b.get(8);
        r.order=b.get(8);
        require(r.lag>=1 && r.order>=1 && r.order<=7 && r.lag+r.order<=14);
    }
    require(region[0].end<region[1].end && region[1].end<region[2].end && region[2].end==63);
    for (auto& r:region) for (unsigned i=0;i<=r.order;++i)
        for (auto& x:r.coefficients[i]) {
            x=scalar();
            require(i || x==1);
        }
    for (unsigned q=0;q<2;++q) {
        const unsigned m=8>>q;
        for (unsigned i=0;i<=4*m;++i) {
            scale[q][i]=b.get(8);
            require(scale[q][i]<=m);
            alpha[q][i]=scalar();
        }
        for (unsigned i=0;i<=m;++i)
            for (unsigned j=0;j<=m;++j) beta[q][i][j]=scalar();
    }
    for (auto& tree:joint) tree.init(b);
    require(b.remaining()==0);
}

AcplControl AcplState::read(const AcplTables& plan,Bytes bytes,size_t at,
                             const ExtensionConfig& cfg,unsigned slots) {
    require(cfg.paramBands<4 && cfg.couplingStart<=8 && slots>=6 && slots<=32);
    require(cfg.codec==2 || cfg.codec==3 || cfg.codec==4);
    Bits b(bytes);
    b.skip(at);
    AcplControl out;
    out.steep=b.flag();
    out.count=b.get(1)+1;
    if (out.steep) for (unsigned i=0;i<out.count;++i) {
        out.times[i]=b.get(5);
        require(out.times[i]<slots && (!i || out.times[i]>out.times[i-1]));
    }
    const bool stereo=cfg.codec==4;
    const auto start=plan.map[cfg.couplingStart][cfg.paramBands];
    const auto bands=plan.map[63][cfg.paramBands]+1;
    require(start<bands);
    auto next=prior;
    using Quantized=decltype(prior);
    Quantized sets[2]{};
    for (unsigned j=0;j<(stereo?11u:2u);++j) {
        const unsigned id=!stereo && j==1?2:j;
        const unsigned kind=id<2?0:id<4?1:id==4?2:3;
        const bool coarse=id>=5?cfg.quant1:cfg.quant0;
        const unsigned base=6*kind+3*unsigned(coarse);
        for (unsigned set=0;set<out.count;++set) {
            const bool temporal=b.flag();
            require(!temporal || ready || set);
            int q=0;
            for (unsigned i=start;i<bands;++i) {
                const auto role=temporal?2:i>start?1:0;
                const auto change=plan.books[base+role].read(b,role!=0 || kind==3);
                q=(temporal?next[id][i]:q)+change;
                const int maximum=(kind==0?32:kind==1?8:kind==2?16:20)>>coarse;
                require(q>=(kind==3?-maximum:0) && q<=maximum);
                next[id][i]=sets[set][id][i]=q;
            }
        }
    }
    const unsigned q=cfg.quant0;
    for (unsigned set=0;set<out.count;++set) {
        const auto& raw=sets[set];
        for (unsigned k=cfg.couplingStart;k<64;++k) {
            const auto i=plan.map[k][cfg.paramBands];
            require(i>=start && i<bands);
            auto& v=out.values[set][k];
            for (unsigned c=0;c<(stereo?2u:1u);++c) {
                const int idx=raw[c][i];
                v[c]=plan.alpha[q][idx];
                v[2+c]=plan.beta[q][raw[2+c][i]][plan.scale[q][idx]];
            }
            if (stereo) {
                v[4]=raw[4][i]*(q?.25:.125);
                for (unsigned j=5;j<11;++j) v[j]=raw[j][i]*(cfg.quant1?3276.:1638.)/16384;
            }
        }
    }
    out.endBit=b.position();
    prior=next;
    ready=true;
    return out;
}
}

namespace ac4 {
QmfSlot Decorrelator::process(const AcplTables& plan,const QmfSlot& in,unsigned variant) {
    require(variant<3);
    x[ix]=in;
    std::array<double,15> energy{},gain{};
    QmfSlot output;
    unsigned region=0;
    for (unsigned k=0;k<64;++k) {
        require(std::abs(in[k])<1e120);
        energy[plan.map[k][0]]+=std::norm(in[k]);
        if (k>plan.region[region].end) ++region;
        const auto& r=plan.region[region];
        std::complex<double> z{};
        for (unsigned j=0;j<=r.order;++j) {
            z+=r.coefficients[r.order-j][variant]*x[(ix+15-j-r.lag)%15][k];
            if (j) z-=r.coefficients[j][variant]*y[(iy+8-j)%8][k];
        }
        require(std::abs(z)<1e120);
        output[k]=y[iy][k]=z;
    }
    ix=(ix+1)%15;
    iy=(iy+1)%8;
    for (unsigned j=0;j<15;++j) {
        peak[j]=std::max(energy[j],peak[j]*.76592833836465);
        smooth[j]=.75*smooth[j]+.25*energy[j];
        diff[j]=.75*diff[j]+.25*(peak[j]-energy[j]);
        gain[j]=1.5*diff[j]>smooth[j]?smooth[j]/(1.5*(diff[j]+1e-9)):1.;
    }
    for (unsigned k=0;k<64;++k) output[k]*=gain[plan.map[k][0]];
    return output;
}

namespace {
struct Interpolation {
    const AcplSet& start;
    const AcplSet& end;
    double position;
    double operator()(unsigned k,unsigned j) const {
        return std::lerp(start[k][j],end[k][j],position);
    }
    double product(unsigned k,unsigned i,unsigned j) const {
        return std::lerp(start[k][i]*start[k][j],end[k][i]*end[k][j],position);
    }
};
Interpolation blend(const AcplSet& before,const AcplControl& ctrl,unsigned t,unsigned n) {
    require(ctrl.count==1 || ctrl.count==2);
    const auto& first=ctrl.values[0];
    bool both=ctrl.count==2;
    if (ctrl.steep) {
        if (t<ctrl.times[0]) return {before,before,0};
        if (both && t>=ctrl.times[1]) return {first,ctrl.values[1],1};
        return {first,first,0};
    }
    const unsigned split=both?n/2:n;
    if (t<split) return {before,first,double(t+1)/split};
    return {first,ctrl.values[1],double(t-split+1)/(n-split)};
}
}
void AcplSynthesis::pair(const AcplTables& plan,const AcplControl& ctrl,
                         QmfFrame& a,QmfFrame& b,unsigned slots,unsigned start,unsigned variant) {
    require(slots>=6 && slots<=32 && start<=8 && &a!=&b);
    for (unsigned t=0;t<slots;++t) {
        auto mix=blend(previous,ctrl,t,slots);
        auto in=a[t];
        for (auto& x:in) x*=2;
        auto side=filters[0].process(plan,in,variant);
        for (unsigned k=0;k<64;++k) {
            const auto mid=a[t][k];
            const auto delta=k<start?b[t][k]:mid*mix(k,0)+side[k]*(.5*mix(k,2));
            a[t][k]=mid+delta;
            b[t][k]=mid-delta;
        }
    }
    previous=ctrl.values[ctrl.count-1];
}

void AcplSynthesis::field(const AcplTables& plan,const AcplControl& ctrl,
                          std::span<QmfFrame> tracks,unsigned slots) {
    require(slots>=6 && slots<=32 && tracks.size()>=5);
    const double side=std::sqrt(2.);
    for (unsigned t=0;t<slots;++t) {
        auto p=blend(previous,ctrl,t,slots);
        auto l=tracks[0][t],r=tracks[1][t];
        QmfSlot v[3]{},y[3];
        for (unsigned k=0;k<64;++k) {
            l[k]*=1+side;
            r[k]*=1+side;
            for (unsigned i=0;i<3;++i)
                v[i][k]=l[k]*p(k,5+2*i)+r[k]*p(k,6+2*i);
        }
        for (unsigned i=0;i<3;++i) {
            auto s=v[i];
            if (i==2) for (unsigned k=0;k<64;++k) s[k]+=v[0][k]+v[1][k];
            y[i]=filters[i].process(plan,s,i);
        }
        for (unsigned k=0;k<64;++k) {
            for (unsigned j=0;j<2;++j) {
                const auto difference=l[k]*p.product(k,5+2*j,j)+r[k]*p.product(k,6+2*j,j)+
                                      y[j][k]*p(k,2+j);
                const auto mid=.5*v[j][k]+.25*y[2][k]*p(k,4);
                const auto delta=.5*difference+.25*y[2][k]*p.product(k,4,j);
                tracks[j][t][k]=mid+delta;
                tracks[3+j][t][k]=side*(mid-delta);
            }
            tracks[2][t][k]=side*(v[2][k]-.5*y[2][k]*p(k,4));
        }
    }
    previous=ctrl.values[ctrl.count-1];
}
}
