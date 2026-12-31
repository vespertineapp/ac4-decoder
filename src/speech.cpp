#include "speech.hpp"
#include "range.hpp"
#include <bit>
#include <cmath>
#include <limits>
#include <numeric>

namespace ac4::detail {
void SpeechTables::read(Bits& in) {
    auto cumulative=[&](auto& row) {
        for (auto& x:row) x=in.get(16);
        require(row.front()==0 && row.back()==32768 && std::is_sorted(row.begin(),row.end()));
    };
    cumulative(envCdf);
    cumulative(gainCdf);
    cumulative(cdf);
    for (auto& x:dither) {
        x=in.get(16);
        require(x<32768 && x%8==0);
    }
    auto integers=[&](auto& row,int low,int high) {
        for (auto& x:row) {
            x=std::bit_cast<int>(in.get(32));
            require(x>=low && x<=high);
        }
    };
    integers(step,0,200000);
    integers(maxIndex,0,100);
    require(step[0]==0 && maxIndex[0]==0);
    for (int i=1;i<=20;++i) require(step[i]>0 && step[i]%2==0 && maxIndex[i]>0);
    integers(slopeLin,0,256);
    integers(offsetLin,-8192,8192);
    integers(slopeDb,0,2048);
    integers(offsetDb,-16384,16384);
    for (auto& x:post) {
        x=std::bit_cast<float>(in.get(32));
        require(x>0 && x<2);
    }
    for (auto& x:gain) {
        x=std::bit_cast<float>(in.get(32));
        require(std::abs(x)<=2);
    }
    for (auto& row:widths) {
        unsigned total=0;
        for (auto& x:row) {
            x=in.get(8);
            require(x>0 && x<=32);
            total+=x;
        }
        require(total<=320);
    }
    for (auto& p:prediction) {
        p.radius=int(in.get(8));
        p.depth=int(in.get(8));
        require(p.radius>=2 && p.radius<=5 && p.depth>=1 && p.depth<=3);
        p.weights.resize((2*p.radius+1)*p.depth*33);
        for (auto& x:p.weights) x=uint8_t(in.get(8));
    }
}

namespace {
struct Block {
    bool predicted{},delta{},preserve{};
    int lag{},gain{},offset{};
};
struct Band {
    int allocation{};
    unsigned width{};
    double inverse=1;
};
using Envelope=std::array<int,19>;

void envelope(Arithmetic& code,const SpeechTables& t,Envelope& e,unsigned bands) {
    for (unsigned i=1;i<bands;++i) {
        e[i]=e[i-1]+int(code.symbol(t.envCdf))-16;
        require(e[i]>=-64 && e[i]<=63);
    }
}

// Determine the common level after removing the prescribed fraction of
// linear amplitude. Keep table interpolations and intermediate truncations
// in the fixed-point domains of I 5.2.5.2.2.
void adjust(const SpeechTables& t,std::span<Band> bands,double strength) {
    const int q=int(std::round(strength*1024));
    if (!q) return;
    int lo=63,hi=-64;
    for (auto b:bands) {
        lo=std::min(lo,b.allocation);
        hi=std::max(hi,b.allocation);
    }
    const int factor=hi-lo>13 ? 40960/(3*(hi-lo)) : 1024;
    std::array<int,19> db{};
    std::array<std::pair<int,int>,19> weights{};
    int64_t sum=0;
    int bins=0;
    for (size_t i=0;i<bands.size();++i) {
        db[i]=(bands[i].allocation-lo)*3*factor;
        const int x=db[i]/64, slot=x/64;
        const int w=slot==10 ? 102400 : (t.slopeLin[slot]*x/16+t.offsetLin[slot])*64;
        require(w>=0);
        weights[i]={w,int(bands[i].width)};
        sum+=w*bands[i].width;
        bins+=bands[i].width;
    }
    std::sort(weights.begin(),weights.begin()+bands.size(),std::greater<>());
    const int64_t target=sum/1024*q/128*q/8;
    int64_t removed=0;
    int covered=0,level=weights[0].first;
    for (size_t i=1;i<bands.size() && removed<target;++i) {
        covered+=weights[i-1].second;
        removed+=int64_t(level-weights[i].first)*covered;
        level=weights[i].first;
    }
    if (removed<target) covered=bins;
    if (covered) level+=int((removed-target)/covered);
    const int x=std::max(0,level)/4, slot=x/512;
    const int threshold=slot>=50 ? 40960 :
        (t.slopeDb[slot]*(2*slot)+t.slopeDb[slot]*(x%512)/256+t.offsetDb[slot])*4;
    for (size_t i=0;i<bands.size();++i) {
        const auto weight=std::clamp((db[i]-threshold)*341/1024,0,15360);
        const int change=std::max(0,weight/2048-(i==0 ? 3 : 0));
        bands[i].allocation=std::max(-64,bands[i].allocation-change);
        bands[i].inverse=std::pow(10.,-1.5*weight/(20*1024));
    }
}

// Pseudocode 52 splits the product to fit a 32-bit register. Dither
// values are multiples of eight, so a wide product preserves the same bits.
double coefficient(Arithmetic& code,const SpeechTables& t,int alloc,unsigned dither,
                   bool addDither,double preserve) {
    const int step=t.step[alloc];
    const auto target=code.target();
    auto cdf=[&](int x) {return t.cdf[352+std::clamp(x,-327680,327680)/1024];};
    for (int index=0;index<=t.maxIndex[alloc]+1;++index) {
        int mid=int((int64_t(index)*32768-dither)*step/32768);
        const auto left=cdf(mid-step/2),right=cdf(mid+step/2);
        if (target<left) break;
        if (target>=right) continue;
        code.consume(left,right);
        const double center=mid/32768.;
        if (addDither) {
            const double gain=t.post[alloc-1];
            return center*std::max(gain,std::sqrt(gain)*preserve);
        }
        if (!index) return 0;
        // Conditional mean of a one-sided exponential over the quantizer cell.
        const double width=step/32768.;
        return center-width/2+1/std::sqrt(2.)-width/std::expm1(std::sqrt(2.)*width);
    }
    // No sign mapping or catch-all interval is given by pseudocodes 50–53.
    throw Error::unsupported;
}

void predict(const SpeechTables& t,const SpeechState& state,double period,std::span<double> out) {
    const int delay=period>81./32;
    period-=delay;
    const int slot=period<=9./32 ? 0 : int(std::floor(16*period+.5))-4;
    require(slot>=0 && slot<37);
    const auto& p=t.prediction[slot];
    for (int bin=0;bin<int(out.size());++bin) {
        double acc=0;
        for (int u=-p.radius;u<=p.radius;++u) {
            int at=bin+u;
            if (at<0) at=-1-at;
            if (at>=int(out.size())) continue;
            const double phase=period*(2*bin+u+1)/4;
            const double phi=std::floor(phase+.5)-phase;
            const int eta=std::clamp(int(std::floor(64*phi/std::min(2*period,1.)+.5)),-32,32);
            const int freq=p.radius+(eta<0 ? -u : u);
            for (int k=0;k<p.depth;++k) {
                const auto i=(freq*p.depth+k)*33+std::abs(eta);
                double weight=(p.weights[i]-146)*(1.1787855/128);
                if ((k%2==0) && ((bin%2==1)!=(eta<0))) weight=-weight;
                acc+=weight*state.prior[k+delay][at];
            }
        }
        out[bin]=acc;
    }
}
}

void SpeechTables::decode(Bits& in,bool independent,unsigned base,SpeechState& state,
                          const std::array<float,256>& noise,std::span<double> lines,
                          std::vector<unsigned>& windows) const {
    bool reset=independent || in.flag();
    const auto granule=base>=1536 ? base/2 : base;
    require(base<=lines.size() && granule);
    unsigned pos=0;
    while (pos<base) {
        const unsigned count=in.flag() ? 4 : 1;
        require(count==1 || granule>=768);
        const auto n=granule/count;
        const unsigned lengths[]={192,240,256,384,512,768,960,1024};
        const auto index=std::find(std::begin(lengths),std::end(lengths),n)-lengths;
        require(index<8);
        if (reset) {
            state={};
            state.base=base;
            state.bands=in.get(3)+12;
        }
        require(state.base==base && state.bands>=12 && state.bands<=19);
        const auto bands=state.bands;
        const auto& width=widths[index];
        const unsigned bins=std::accumulate(width.begin(),width.begin()+bands,0u);
        require(bins<=n);
        Block b[4]{};
        for (unsigned j=reset;j<count;++j) {
            b[j].predicted=in.flag();
            b[j].delta=b[j].predicted && !(reset && j==1) && in.flag();
        }
        Envelope current{};
        current[0]=int(in.get(5))-28;
        if (count==4) {
            if (reset) state.envelope[0]=int(in.get(5))-28;
            for (auto& x:b) x.gain=int(in.get(4))-8;
        }
        for (unsigned j=0;j<count;++j) {
            if (b[j].predicted) b[j].lag=int(in.get(b[j].delta?4:9));
            b[j].preserve=in.flag();
            b[j].offset=int(in.get(5))-1;
        }
        Arithmetic code(in);
        envelope(code,*this,current,bands);
        if (reset && count==4) envelope(code,*this,state.envelope,bands);
        for (unsigned j=0;j<count;++j) {
            const auto& block=b[j];
            const double g=block.predicted ? gain[code.symbol(gainCdf)] : 0;
            state.lag=block.lag+(block.delta ? state.lag-8 : 0);
            require(state.lag>=0 && state.lag<=509);
            const double period=640*std::exp2((state.lag-509)/170.)/n;
            const unsigned delay=reset ? 0 : unsigned(std::round(period));
            require(delay<4);
            const double rfu=std::clamp(g<1 ? std::abs(g) : 2-g,0.,1.);
            const double variance=std::sqrt(1-rfu*rfu);
            const int threshold=rfu>.75 && !block.preserve ? 3 : 5;
            std::array<Band,19> config{};
            for (unsigned k=3;k>0;--k) state.levels[k]=state.levels[k-1];
            for (unsigned k=0;k<bands;++k) {
                const int e=state.envelope[k];
                const int value=int(std::round(e+(current[k]-e)*double(j+1)/count));
                const auto gainIndex=k>=2 ? block.gain : 0;
                state.levels[0][k]=std::exp2(value*.5)*std::pow(10.,gainIndex*.1);
                config[k].width=width[k];
                config[k].allocation=std::clamp(value+int(std::round(2.*gainIndex/3)),-64,63);
            }
            if (rfu>0 && !block.preserve) adjust(*this,std::span(config).first(bands),rfu);
            int maximum=-64;
            for (unsigned k=0;k<bands;++k) maximum=std::max(maximum,config[k].allocation);
            std::array<double,320> next{};
            if (block.predicted) predict(*this,state,period,std::span(next).first(bins));
            unsigned bin=0;
            for (unsigned k=0;k<bands;++k) {
                const int alloc=std::clamp(config[k].allocation-maximum+block.offset,0,20);
                const bool preserve=block.preserve && k>1;
                const bool use=alloc<threshold;
                for (unsigned i=0;i<width[k];++i,++bin) {
                    const unsigned random=dither[state.dither.index()];
                    const double residual=alloc ?
                        coefficient(code,*this,alloc,use?random:0,use,preserve?variance:0) :
                        state.noise.next(noise)*(preserve?variance:1-rfu);
                    double prediction=0;
                    if (next[bin]!=0) {
                        require(state.levels[delay][k]>0);
                        prediction=next[bin]*g/state.levels[delay][k];
                    }
                    next[bin]=(residual*config[k].inverse+prediction)*state.levels[0][k];
                    require(std::abs(next[bin])<=std::numeric_limits<float>::max());
                }
            }
            require(n<=base-pos);
            std::copy_n(next.begin(),bins,lines.begin()+pos);
            for (int k=4;k>0;--k) state.prior[k]=state.prior[k-1];
            state.prior[0]=next;
            windows.push_back(n);
            pos+=n;
        }
        code.finish();
        state.envelope=current;
        reset=false;
    }
}
}
