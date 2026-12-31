#include "metadata.hpp"
#include "bits.hpp"
#include <cmath>
namespace ac4 {
using namespace detail;
unsigned channelWidth(ChannelTarget target,bool bass) {
    unsigned t=unsigned(target);
    require(t<9);
    return 5+2*(t/3+t%3)+bass;
}
// I 6.2.17 and II 5.10.2.5. Horizontal channels, tops, then optional LFE.
std::vector<float> conventionalMix(std::span<const float> pcm,unsigned mode,bool base,
                                   const MixInfo& mix,ChannelTarget target,bool legacy) {
    require(mode<=10);
    const bool low=mode>=4 && !(mode%2);
    const auto t=unsigned(target),width=channelWidth(target,low);
    const auto n=mode<=2?mode+1:(mode<=4?5:7)+low;
    require(pcm.size()%n==0 && pcm.size()/n<=8192);
    const unsigned horizontal=5+2*(t/3);
    const double half=std::numbers::sqrt2/2,level=std::exp2(mix.layoutCorrections[t]/6);
    std::vector<float> out(pcm.size()/n*width);
    for (unsigned i=0;i<pcm.size()/n;++i) {
        const auto x=pcm.subspan(i*n,n);
        std::array<double,14> y{};
        if (low) y[width-1]=x.back();
        if (!mode) {
            if (legacy) y[0]=y[1]=x[0]*half;
            else y[2]=x[0];
        } else {
            for (unsigned c=0;c<(mode<=2?n:5);++c) y[c]=x[c];
            if (mode>=5) for (unsigned c=0;c<2;++c) {
                if (mode<=6 && horizontal>=7) y[5+c]=x[5+c];
                else if (mode>=9 && t%3==2) y[horizontal+c]=x[5+c];
                else if (mode<=6 || base) y[3+c]=(y[3+c]+x[5+c])*half;
                else y[c]+=x[5+c]*half;
            }
        }
        for (unsigned c=0;c<width;++c) {
            const auto value=float(y[c]*level);
            require(std::isfinite(value));
            out[i*width+c]=value;
        }
    }
    return out;
}
// Main speakers in L R C Ls Rs [Lb Rb] [Lscr Rscr] order, tops, then bass.
std::vector<float> customMix(std::span<const float> pcm,unsigned mode,const MixInfo& mix,ChannelTarget target) {
    require(mode>=11 && mode<=14 && mix.presence<16);
    const bool low=!(mode&1),back=mix.presence&8,screen=mode>=13;
    unsigned t=unsigned(target),n=11+2*screen+low,width=channelWidth(target,low);
    const unsigned top=mix.presence&3,horizontal=5+2*(t/3),pairs=t%3;
    require(pcm.size()%n==0 && pcm.size()/n<=8192);
    const double half=std::sqrt(.5),correction=std::exp2(mix.layoutCorrections[t]/6);
    Downmix m;
    if (t<5 && top && (back || t<3)) m=mix.custom[t];
    else {m.screenLR=1;m.screenC=0;}
    require((m.front.speaker==0 || m.front.speaker==3 || (m.front.speaker==5 && horizontal>5)) &&
            (m.back.speaker==0 || m.back.speaker==3 || (m.back.speaker==5 && horizontal>5)));
    std::vector<float> out((pcm.size()/n)*width);
    for (unsigned i=0;i<pcm.size()/n;++i) {
        auto x=pcm.subspan(i*n,n);
        std::array<double,14> y{};
        if (low) y[width-1]=x.back();
        if (mix.presence&4) y[2]=x[2];
        for (unsigned c=0;c<2;++c) {
            y[c]=x[screen?11+c:c];
            if (screen) {
                if (horizontal==9) y[7+c]=x[c];
                else {y[c]+=m.screenLR*x[c];y[2]+=m.screenC*x[c];}
            }
            if (back && horizontal==5) y[3+c]=m.surround*(double(x[3+c])+x[5+c]);
            else {
                y[3+c]=x[3+c];
                if (back) y[5+c]=x[5+c];
            }
            if (!top) continue;
            double first=x[(top==2?9:7)+c],second=top==3?x[9+c]:0;
            if (!pairs) {
                y[m.front.speaker+c]+=m.front.gain*first;
                y[m.back.speaker+c]+=m.back.gain*second;
            } else if (pairs==1) y[horizontal+c]=top==3?m.height*(first+second):first;
            else {
                y[horizontal+c]=top==3?first:first*half;
                y[horizontal+c+2]=top==3?second:first*half;
            }
        }
        for (unsigned c=0;c<width;++c) {
            out[i*width+c]=float(y[c]*correction);
            require(std::isfinite(out[i*width+c]));
        }
    }
    return out;
}
}
