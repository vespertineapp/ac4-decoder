#include "dynamics.hpp"
#include <cmath>
#include <bit>
namespace ac4 {
using namespace detail;
namespace {
double segment(double x,double a,double b,double left,double right) noexcept {
    return b>a?left+(x-a)*(right-left)/(b-a):left;
}
Curve transmitted(Bits& b) {
    Curve c;
    c.low=-int(b.get(4));
    c.high=b.get(4);
    c.boost=b.get(4);
    c.boostKnee=c.low;
    if (c.boost) {
        unsigned width=1+b.get(5);
        if (b.flag()) {
            c.boostMid=1+b.get(4);
            c.boostKnee-=1+b.get(5);
        }
        c.boostAt=c.boostKnee-width;
    } else c.boostAt=c.low;
    c.cut=-int(b.get(5));
    c.cutKnee=c.high;
    if (c.cut) {
        unsigned width=1+b.get(6);
        if (b.flag()) {
            c.cutMid=-1-int(b.get(5));
            c.cutKnee+=1+b.get(5);
        }
        c.cutAt=c.cutKnee+width;
    } else c.cutAt=c.high;
    if (!b.flag()) {
        c.attack=5*b.get(8); c.release=40*b.get(8);
        c.fastAttack=5*b.get(8); c.fastRelease=20*b.get(8);
        c.adaptive=b.flag();
        if (c.adaptive) { c.up=b.get(5);c.down=b.get(5); }
    }
    return c;
}
unsigned subframes(unsigned slots) {
    if (slots==6) return 1;
    if (slots==15 || slots==30) return slots/5;
    require(slots==8 || slots==12 || slots==16 || slots==24 || slots==32);
    return slots/4;
}
unsigned group(unsigned mode,bool base,unsigned ch) {
    if (mode==15) {
        if (ch==4) return 1;
        if (ch==5 || (ch>=10 && ch<=17)) return 3;
        return ch>=6 && ch<22 ? 2:0;
    }
    if (ch<2) return 0;
    if (ch==2) return 1;
    if (ch<5) return 2;
    if (mode<=4) return 0;
    if (mode<=10) return ch<7 && (mode<=6 || base)?2:0;
    if (ch>=11) return 0;
    return ch==7 || ch==8 ? 2:3;
}
}
double Curve::db(double x) const noexcept {
    if (x<low) {
        if (x<=boostAt) return boost;
        if (x<boostKnee) return segment(x,boostAt,boostKnee,boost,boostMid);
        return segment(x,boostKnee,low,boostMid,0);
    }
    if (x>high) {
        if (x>=cutAt) return cut;
        if (x>cutKnee) return segment(x,cutKnee,cutAt,cutMid,cut);
        return segment(x,high,cutKnee,0,cutMid);
    }
    return 0;
}
ToolTables::ToolTables(Bytes bytes) {
    require(bytes.size()==packSize);
    Bits b(bytes);
    drc.init(b);
    for (auto& book:absolute) book.init(b);
    for (auto& book:difference) book.init(b);
    for (auto& c:profiles) {
        int v[16];
        for (auto& x:v) x=int16_t(b.get(16));
        c.low=v[0]; c.high=v[1];
        c.boost=v[2]; c.boostKnee=c.low; c.boostAt=v[4];
        c.cut=v[5]; c.cutKnee=v[6]?v[7]:v[1]; c.cutAt=v[8];c.cutMid=v[9];
        c.attack=v[10];c.release=v[11];c.fastAttack=v[12];c.fastRelease=v[13];
        c.up=v[14];c.down=v[15];c.adaptive=true;
        require(c.boostAt<=c.low && c.low<=0 && c.high>=0 && c.cutAt>=c.cutKnee &&
                c.cutKnee>=c.high && c.attack>=0 && c.release>=0 && c.fastAttack>=0 &&
                c.fastRelease>=0 && c.cut>=-64 && c.boost<=64 && std::abs(c.cutMid)<=64);
    }
    for (auto& x:pan) {
        uint64_t word=b.get(32);
        x=std::bit_cast<double>((word<<32)|b.get(32));
        require(x>=0 && x<=1);
    }
    unsigned start=0;
    for (auto& x:last) {
        x=b.get(8);
        require(x>=start && x<64);
        start=x+1;
    }
    require(!b.remaining());
}
void DrcReader::config(Bits& b,const ToolTables& tables) {
    modes={};
    count=1+b.get(3);
    for (unsigned j=0;j<count;++j) {
        const auto id=order[j]=b.get(3);
        auto& m=modes[id];
        require(!m.defined);
        int lo=id==0?-31:id==1?-26:-16;
        int hi=id==0?-27:id==1?-17:0;
        if (id>3) {lo=-int(b.get(5));hi=-int(b.get(5));}
        if (b.flag()) {
            unsigned src=b.get(3);
            require(modes[src].defined);
            m=modes[src];
        } else {
            m.preset=b.flag();
            if (!m.preset) {
                if (b.flag()) m.curve=transmitted(b);
                else m.config=b.get(2);
            }
        }
        m.low=lo;m.high=hi;m.defined=true;
    }
    auto profile=b.get(3);
    for (auto& m:modes) if (m.preset) {
        require(profile<tables.profiles.size());
        m.curve=tables.profiles[profile];
    }
}
DrcFrame DrcReader::read(Bits& b,const ToolTables& tables,unsigned mode,unsigned slots,bool independent,
                         double target,bool headphones) {
    require(mode<=15);
    DrcFrame selected;
    const auto n=subframes(slots);
    if (independent) count=0;
    const bool present=b.flag();
    if (present && independent) config(b,tables);
    if (present) require(count!=0);
    int best=-1;
    bool curves=false;
    for (unsigned j=0;j<count;++j) {
        auto id=order[j];
        auto& m=modes[id];
        DrcFrame d;
        d.config=m.config;
        d.curve=m.curve;
        d.active=true;
        if (m.curve) curves=true;
        else if (present) {
            unsigned size=b.get(6);
            if (b.flag()) size+=b.variable(2,frameLimit)<<6;
            auto data=b.take(size);
            unsigned version=data.get(2);
            if (version>1) continue;
            d.frames=m.config?n:1;
            unsigned bands=m.config?1u<<(m.config-1):1;
            unsigned groups=m.config?(mode>=11?4:mode>=3?3:1):1;
            if (mode==2 && m.config) throw Error::unsupported;
            for (unsigned c=0;c<groups;++c) for (unsigned k=0;k<bands;++k) {
                for (unsigned t=0;t<d.frames;++t) {
                    int value;
                    if (!c && !k && !t) value=int(data.get(7))-64;
                    else {
                        int ref=t?d.db[c][k][t-1]:k?d.db[c][k-1][0]:d.db[c-1][0][0];
                        value=ref+tables.drc.read(data,true);
                    }
                    require(value>=-128 && value<=127);
                    d.db[c][k][t]=value;
                }
            }
            if (!version) require(data.remaining()==0);
        } else continue;
        if (target>m.low && target<m.high && int(id)>best && id!=(headphones?2u:3u)) {
            selected=d;
            best=int(id);
        }
    }
    if (present && curves) {selected.reset=b.flag();b.skip(2);}
    return selected;
}
void DrcSynthesis::apply(const DrcFrame& d,std::span<QmfFrame> q,unsigned mode,bool base,
                         unsigned slots,unsigned hz,double linear,std::span<const double> levels) {
    require(q.size()<=24 && mode<=15 && (hz==48000 || hz==44100) && std::isfinite(linear));
    const unsigned duration=d.durationSlots?d.durationSlots:slots;
    require(slots && slots<=duration && d.firstSlot<=duration-slots);
    auto n=subframes(duration);
    require(!d.active || (d.curve?levels.size()==slots:d.frames==(d.config?n:1)));
    for (unsigned t=0;t<slots;++t) {
        if (d.curve && d.active) {
            auto& p=*d.curve;
            double level=levels[t],target=std::pow(10.,p.db(level)/20);
            require(std::isfinite(level) && std::isfinite(target));
            double step=level-previous;
            double time=step>0 ? (p.adaptive && step>p.up?p.fastAttack:p.attack):
                                 (p.adaptive && -step>p.down?p.fastRelease:p.release);
            double a=started && !(d.reset && !t) && time>0 ? std::exp2(-64000./hz/time):0;
            gain=a*gain+(1-a)*target;
            previous=a*previous+(1-a)*level;
            started=true;
        }
        for (unsigned c=0;c<q.size();++c) {
            double factor=linear*(d.active && d.curve?gain:1.);
            auto& slot=q[c][t];
            if (d.active && !d.curve) {
                unsigned g=d.config?group(mode,base,c):0;
                unsigned sf=(d.firstSlot+t)*d.frames/duration;
                double gains[4];
                for (unsigned i=0;i<4;++i) gains[i]=factor*std::exp2(d.db[g][i][sf]/6.);
                for (unsigned k=0;k<64;++k) {
                    unsigned band=d.config<2?0:d.config==2?(k>=5):unsigned(k>=1)+(k>=5)+(k>=17);
                    slot[k]*=gains[band];
                }
            } else if (factor!=1) for (auto& v:slot) v*=factor;
        }
    }
}
}
