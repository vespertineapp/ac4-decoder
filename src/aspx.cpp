#include "aspx.hpp"
#include <cmath>
#include <algorithm>
#include <bit>

namespace ac4 {
using namespace detail;
std::vector<TrackPair> aspxGroups(unsigned mode,unsigned codec) {
    require(mode<=15 && codec<=4);
    if (!codec) return {};
    if (mode==0 || (mode==1 && codec>1)) return {{0,0}};
    if (mode==1) return {{0,1}};
    if (mode==2) return {{0,1},{2,2}};
    if (mode<=4) {
        if (codec==4) return {{0,1}};
        if (codec>1) return {{0,1},{2,2}};
        return {{0,1},{3,4},{2,2}};
    }
    if (mode<=10) {
        if (codec>1) return {{0,1},{3,4},{2,2}};
        if (mode==7 || mode==8) return {{0,1},{5,6},{2,2},{3,4}};
        return {{0,1},{3,4},{2,2},{5,6}};
    }
    if (mode<=14) {
        if (codec==4) return {{0,1},{3,4},{2,2}};
        if (codec>1) return {{0,1},{3,4},{5,6},{2,2}};
        if (mode>=13) return {{3,7},{4,8},{2,2},{11,0},{12,1},{5,9},{6,10}};
        return {{3,7},{4,8},{2,2},{0,1},{5,9},{6,10}};
    }
    std::vector<TrackPair> result;
    for (unsigned c=2;c<24;c+=2) result.push_back({c,c+1});
    return result;
}

AspxTables::AspxTables(Bytes data) {
    require(data.size()==13040);
    Bits b(data);
    for (unsigned i=0;i<2;++i) {
        auto& row=templates[i];
        for (unsigned j=0;j<21+2*i;++j) {
            auto x=b.get(8);
            require(x && x<=64 && (row.empty() || x>row.back()));
            row.push_back(x);
        }
    }
    for (auto& entry:books) entry.init(b);
    auto scalar=[&] {
        const uint64_t hi=b.get(32);
        double x=std::bit_cast<double>((hi<<32)|b.get(32));
        require(std::abs(x)<=2);
        return x;
    };
    for (auto& row:chirp) for (auto& x:row) {
        x=scalar();
        require(x>=0 && x<=1);
    }
    for (auto& z:noise) {
        double r=scalar();
        z={r,scalar()};
    }
    require(!b.remaining());
}

namespace {
AspxGrid grid(const AspxTables& plan,const ExtensionConfig& cfg,unsigned base,unsigned xover) {
    require(base==2048 || base==1920 || base==1536 || base==1024 || base==960 ||
            base==768 || base==512 || base==384);
    require(cfg.start<8 && cfg.stop<4 && cfg.noiseGroups<4 && cfg.resolution<4);
    const auto& row=plan.templates[cfg.scale];
    const unsigned first=2*cfg.start,skip=2*cfg.stop;
    require(row.size()>first+skip+xover+1);
    AspxGrid out;
    out.stride=base>=1536?2:1;
    out.slots=base/(64*out.stride);
    out.master.assign(row.begin()+first,row.end()-skip);
    out.high.assign(out.master.begin()+xover,out.master.end());
    const unsigned count=unsigned(out.high.size())-1;
    out.low.push_back(out.high.front());
    for (unsigned j=2-count%2;j<=count;j+=2) out.low.push_back(out.high[j]);
    const auto span=double(out.high.back())/out.high.front();
    const unsigned size=std::max(1u,unsigned(std::floor(cfg.noiseGroups*std::log2(span)+.5)));
    require(size<=5 && size<out.low.size());
    unsigned index=0;
    out.noise.push_back(out.low.front());
    for (unsigned j=size;j;--j) {
        index+=(unsigned(out.low.size())-1-index)/j;
        out.noise.push_back(out.low[index]);
    }
    return out;
}

void framing(Bits& b,AspxChannel& ch,const ExtensionConfig& cfg,unsigned slots,
             bool independent,unsigned prior,bool variable) {
    ch.type=!b.flag()?0:!b.flag()?1:2+b.get(1);
    unsigned edges[6]{};
    bool fixedHigh=false;
    unsigned count;
    // I 5.7.6.3.3.1 prefers matching border classes. A zero right offset
    // in pseudocode 76 ends at exactly the next fixed start, without overlap.
    if (!independent && (ch.type>=2)!=variable)
        require(variable && prior==slots && ch.type<2);
    if (ch.type==0) {
        count=1u<<b.get(1+cfg.moreEnvelopes);
        require(count<=4);
        if (!cfg.resolution) fixedHigh=b.flag();
        for (unsigned j=1;j<count;++j) {
            // Nearest borders, even rounding at half slots for the six-slot case.
            edges[j]=slots==15?j*(16/count):
                     slots==6 && count==4 && j==3?4:(j*slots+count/2)/count;
        }
        edges[count]=slots;
    } else {
        const unsigned width=slots<=8?1:2;
        unsigned left=0,right=0,stop=slots;
        if (ch.type>=2) {
            edges[0]=independent?b.get(2):prior-slots;
            left=b.get(width);
            for (unsigned j=0;j<left;++j) edges[j+1]=edges[j]+2+2*b.get(width);
        }
        if (ch.type!=2) {
            stop+=b.get(2);
            right=b.get(width);
        }
        count=left+right+1;
        require(count<=5);
        edges[count]=stop;
        for (unsigned j=count;j>count-right;--j) {
            const auto w=2+2*b.get(width);
            require(edges[j]>=w);
            edges[j-1]=edges[j]-w;
        }
        ch.pointer=int(b.get(std::bit_width(count+1)))-1;
        require(ch.pointer<=int(count));
    }
    ch.coarse=cfg.quantize && (ch.type || count!=1);
    ch.signal.resize(count);
    for (unsigned j=0;j<count;++j) {
        auto& e=ch.signal[j];
        e.first=edges[j];
        e.last=edges[j+1];
        require(e.first<e.last && e.last<=slots+3);
        switch (cfg.resolution) {
            case 0: e.high=ch.type?b.flag():fixedHigh; break;
            case 1: e.high=false; break;
            case 2: e.high=(int(j)<ch.pointer && slots>8) ||
                           (e.last-e.first>slots/6.+3.25); break;
            case 3: e.high=true; break;
        }
        if (!ch.type && j) e.high=ch.signal[0].high;
    }
    ch.noise.resize(count>1?2:1);
    ch.noise.front().first=edges[0];
    ch.noise.back().last=edges[count];
    if (count>1) {
        unsigned middle=count/2;
        if (ch.type==2) middle=ch.pointer<0?1:count-1;
        else if (ch.type) middle=ch.pointer<0?count-1:
                            unsigned(std::clamp(ch.pointer,1,int(count-1)));
        ch.noise.front().last=ch.noise.back().first=edges[middle];
    }
}

void masks(Bits& b,AspxFrame& frame,unsigned channels) {
    auto& a=frame.ch[0];
    auto& z=frame.ch[1];
    const unsigned n=unsigned(frame.grid.high.size()-1);
    for (unsigned c=0;c<channels;++c) {
        auto& ch=frame.ch[c];
        for (auto& e:ch.signal) e.temporal=b.flag();
        for (auto& e:ch.noise) e.temporal=b.flag();
    }
    for (unsigned c=0;c<channels;++c) {
        for (unsigned j=0;j+1<frame.grid.noise.size();++j)
            frame.ch[c].tna[j]=c && frame.balance?a.tna[j]:b.get(2);
    }
    auto flags=[&](auto& x,unsigned size) {
        require(size<=x.size());
        for (unsigned i=0;i<size;++i) x[i]=b.flag();
    };
    for (unsigned c=0;c<channels;++c) if (b.flag()) flags(frame.ch[c].harmonic,n);
    if (b.flag()) for (unsigned c=0;c<channels;++c)
        if (channels==1 || b.flag()) flags(frame.ch[c].frequency,n);
    if (b.flag()) {
        const bool copy=channels==2 && b.flag();
        const bool left=channels==1 || copy || b.flag();
        const bool right=channels==2 && !copy && b.flag();
        if (left) flags(a.time,frame.grid.slots);
        if (right) flags(z.time,frame.grid.slots);
        if (copy) z.time=a.time;
    }
}

void values(Bits& b,const AspxTables& plan,AspxFrame& frame,unsigned channel,
            bool noise,const Envelope* prior) {
    auto& ch=frame.ch[channel];
    const bool pan=channel && frame.balance;
    const unsigned group=noise ? 4+unsigned(pan) : 2*unsigned(pan)+unsigned(ch.coarse);
    for (auto& e:noise?ch.noise:ch.signal) {
        const auto& bounds=noise ? frame.grid.noise : e.high ? frame.grid.high : frame.grid.low;
        require(!e.temporal || prior);
        int q=0;
        for (unsigned j=0;j+1<bounds.size();++j) {
            const unsigned kind=e.temporal?2:(j?1:0);
            const int delta=plan.books[group*3+kind].read(b,kind>0);
            if (e.temporal) q=prior->quant[bounds[j]];
            q+=delta*(pan?2:1);
            require(q>=-256 && q<=256);
            for (unsigned k=bounds[j];k<bounds[j+1];++k) {
                e.quant[k]=q;
                const double x=q/(noise || ch.coarse ? 1. : 2.);
                e.value[k]=std::exp2(6+(noise?-x:x));
            }
        }
        prior=&e;
    }
}

void balance(AspxFrame& frame,bool noise) {
    auto& a=frame.ch[0];
    auto& z=frame.ch[1];
    auto& left=noise?a.noise:a.signal;
    auto& right=noise?z.noise:z.signal;
    for (unsigned j=0;j<left.size();++j) {
        for (unsigned k=frame.grid.high.front();k<frame.grid.high.back();++k) {
            const auto x=2*left[j].value[k];
            const double ratio=std::exp2(right[j].quant[k]/(noise || a.coarse ? 1.:2.)-12);
            left[j].value[k]=x/(1+1/ratio);
            right[j].value[k]=x/(1+ratio);
        }
    }
}
}

AspxFrame AspxState::read(const AspxTables& plan,Bytes bytes,size_t bit,const ExtensionConfig& cfg,
                          unsigned base,unsigned count,bool independent) {
    require(count==1 || count==2);
    require(independent || (channels==count && length==base),Error::unsupported);
    Bits b(bytes);
    b.skip(bit);
    AspxFrame out;
    const auto cross=independent?b.get(3):offset;
    out.grid=grid(plan,cfg,base,cross);
    for (unsigned c=0;c<count;++c) {
        if (c && b.flag()) {
            out.balance=true;
            out.ch[c]=out.ch[0];
        } else framing(b,out.ch[c],cfg,out.grid.slots,independent,prev[c].signal.last,prev[c].variable);
    }
    masks(b,out,count);
    for (bool noise:{false,true}) for (unsigned c=0;c<count;++c)
        values(b,plan,out,c,noise,independent?nullptr:noise?&prev[c].noise:&prev[c].signal);
    if (out.balance) {
        balance(out,false);
        balance(out,true);
    }
    for (unsigned c=0;c<count;++c) {
        prev[c].signal=out.ch[c].signal.back();
        prev[c].noise=out.ch[c].noise.back();
        prev[c].variable=out.ch[c].type%2;
    }
    offset=cross;
    channels=count;
    length=base;
    out.endBit=b.position();
    return out;
}
}
