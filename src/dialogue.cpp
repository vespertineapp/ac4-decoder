#include "dialogue.hpp"
#include <algorithm>
#include <cmath>
namespace ac4 {
using namespace detail;
namespace {
double dequant(int index,bool cross) {
    require(index>=(cross?-30:0) && index<=(cross?30:31));
    if (cross || index<16) return index/10.;
    if (index==16) return 1.75;
    return 2.+.5*(index-17);
}
}
DialogueFrame DialogueReader::parse(Bits& b,const ToolTables& books,unsigned mode,bool independent,bool copy) {
    DialogueFrame d;
    d.method=method;
    d.maximum=maximum;
    for (unsigned c=0;c<3;++c) if (mask&(4>>c)) d.route[d.count++]=mode==0?0:c;
    auto& state=copy?secondary:primary;
    if (!d.count) { state={}; return d; }
    bool cross=method&1;
    if (cross && !copy && (d.count==1 || independent || !b.flag())) {
        double power=1;
        for (unsigned i=0;i+1<d.count;++i) {
            pan[i]=books.pan[b.get(5)];
            power-=pan[i]*pan[i];
        }
        pan[d.count-1]=std::sqrt(std::max(0.,power));
    }
    std::copy_n(pan,3,d.pan);
    if (independent || !b.flag()) {
        state.mid=!cross && d.count==2 && b.flag();
        int ref=0;
        const State old=state;
        for (auto& channel:state.value) for (int& v:channel) v=0;
        for (unsigned i=0;i<d.count-state.mid;++i) {
            for (unsigned k=0;k<8;++k) {
                int& value=state.value[d.route[i]][k];
                if (independent && !i && !k) value=books.absolute[cross].read(b,cross);
                else value=(independent?ref:old.value[d.route[i]][k])+books.difference[cross].read(b,true);
                ref=value;
            }
            ref=state.value[d.route[i]][0];
        }
        state.share=method>=2?b.get(5)/31.:0;
    }
    d.mid=state.mid;
    d.share=state.share;
    d.bands=books.last.back()+1;
    for (unsigned c=0;c<d.count;++c) {
        unsigned index=0;
        for (unsigned k=0;k<8;++k) {
            double x=dequant(state.value[d.route[c]][k],cross);
            while (index<=books.last[k]) d.param[c][index++]=x;
        }
    }
    return d;
}
DialogueFrame DialogueReader::read(Bits& b,const ToolTables& books,unsigned mode,bool independent,bool reduced) {
    require(mode<=15);
    if (independent) *this={};
    if (!b.flag()) {primary={};secondary={};return {};}
    if (independent || b.flag()) {
        method=b.get(2);
        maximum=3*(b.get(2)+1);
        mask=b.get(3);
        ready=true;
    }
    require(ready && (mode || mask<=1) && (mode!=1 || !(mask&1)));
    auto frame=parse(b,books,mode,independent,false);
    if ((mode==13 || mode==14) && b.flag()) {
        auto other=parse(b,books,mode,independent,true);
        if (reduced) return other;
    }
    else secondary={};
    return frame;
}
DialogueSynthesis::Matrix DialogueSynthesis::targetMatrix(const DialogueFrame& d,unsigned k,double g) {
    const double parametric=g*(1-d.share),waveform=g*d.share;
    Matrix target{};
    if (k<d.bands) for (unsigned i=0;i<d.count;++i) {
        auto& row=target.a[d.route[i]];
        if (d.method&1) {
            for (unsigned j=0;j<d.count;++j)
                row[d.route[j]]=parametric*d.pan[i]*d.param[j][k];
            row[3]=waveform*d.pan[i];
        } else if (d.mid) {
            require(d.count==2);
            for (unsigned j=0;j<2;++j) row[d.route[j]]=parametric*d.param[0][k]*.5;
            row[3]=waveform*.5;
        } else {
            row[d.route[i]]=parametric*d.param[i][k];
            row[3+d.route[i]]=waveform;
        }
    }
    return target;
}
void DialogueSynthesis::apply(const DialogueFrame& d,std::span<QmfFrame> q,unsigned slots,
                               double requested,std::span<const QmfFrame> isolated) {
    require(!q.empty() && slots && slots<=32 && d.count<=3 && d.bands<=64);
    require(requested>=0 && requested<=12 && d.maximum<=12 && d.share>=0 && d.share<=1);
    auto channels=unsigned(std::min<size_t>(3,q.size()));
    for (unsigned i=0;i<d.count;++i) require(d.route[i]<channels);
    const double g=std::pow(10.,std::min(requested,double(d.maximum))/20)-1.;
    for (unsigned k=0;k<64;++k) {
        auto target=targetMatrix(d,k,g);
        for (unsigned t=0;t<slots;++t) {
            const double u=(t+.5)/slots;
            std::complex<double> in[6]{};
            for (unsigned i=0;i<channels;++i) in[i]=q[i][t][k];
            for (unsigned i=0;i<std::min<size_t>(3,isolated.size());++i) in[3+i]=isolated[i][t][k];
            for (unsigned i=0;i<channels;++i) for (unsigned j=0;j<6;++j) {
                double a=last[k].a[i][j]*(1-u)+target.a[i][j]*u;
                if (j>=3 && a!=0) require(j-3<isolated.size(),Error::unsupported);
                q[i][t][k]+=a*in[j];
            }
        }
        last[k]=target;
    }
}
}
