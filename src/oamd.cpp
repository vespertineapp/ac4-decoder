#include "oamd.hpp"
#include "mix.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
namespace ac4 {
using namespace detail;
OamdTables::OamdTables(Bytes data) {
    require(data.size()==packSize);
    Bits b(data);
    for (auto& x:duration) { x=b.get(16); require(x<=2048); }
    auto read=[&]() {
        uint64_t high=b.get(32);
        return std::bit_cast<double>((high<<32)|b.get(32));
    };
    for (auto& x:distance) { x=read(); require(x>=1 && x<=100); }
    for (auto& x:shortDiv) { x=read(); require(x>=0 && x<=1); }
    for (unsigned i=0;i<divergence.size();++i) {
        double x=divergence[i]=read();
        require(i?x>=0 && x<=1:x==-1);
    }
}
namespace {
void additional(Bits& b,ObjectCommon& result) {
    if (b.flag()) {
        unsigned warp=b.get(2);
        require(warp<2,Error::unsupported);
        result.warp=warp;
        b.skip(2);
        unsigned mode=b.get(2);
        require(mode<3);
        for (auto& trim:result.trim) {
            trim.mode=mode;
            if (mode!=2) continue;
            if (b.flag()) {trim.mode=0;continue;}
            if (b.flag()) {trim.mode=1;continue;}
            unsigned mask=b.get(5);
            auto level=[&](bool center) {
                unsigned c=b.get(4);
                require(center || c>=4);
                if (c<4) return std::ldexp(6.,-int(c));
                return c==4?-.75:c==15?-36.:1.5*(4.-c);
            };
            if (mask&16) trim.center=level(true);
            if (mask&8) trim.surround=level(false);
            if (mask&4) trim.height=level(false);
            auto balance=[&]() {
                int sign=b.flag()?1:-1;
                return sign*(b.get(4)+1.)/16;
            };
            if (mask&2) trim.heightBalance=balance();
            if (mask&1) trim.listenerBalance=balance();
        }
    }
    if (b.remaining() && b.flag()) {
        auto& bed=result.bed;
        if (b.flag()) coefficients(b,bed.stereo,true,false);
        if (b.flag()) {
            if (b.flag()) bed.wide=customGain(b);
            if (b.flag()) bed.combine=customGain(b);
            bool outer=false;
            for (unsigned j=0;j<3;++j) if (b.flag()) {
                outer|=j!=0;
                if (b.flag()) bed.routes[1][j]=customRoute(b,true);
                if (b.flag()) bed.routes[0][j]=customRoute(b,false);
            }
            if (outer && b.flag()) bed.fold=customGain(b);
        }
    }
    if (b.remaining() && b.flag()) {
        unsigned mode=b.get(3);
        require(mode<4,Error::unsupported);
        result.headphone=mode;
        if (mode==1 || mode==2) result.noTracking=b.flag();
    }
}
}
ObjectCommon OamdReader::commonData(Bits& b) {
    ObjectCommon result;
    if (!b.flag()) result.screen=(1+b.get(5))/33.;
    result.distribute=b.flag();
    if (b.flag()) {
        unsigned n=1+limited(b.extended(1),4095);
        auto extra=b.take(n*8);
        auto fields=extra;
        additional(fields,result);
        result.extra.reserve(n);
        while (extra.remaining()) result.extra.push_back(uint8_t(extra.get(8)));
    }
    return result;
}
namespace {
unsigned prefix(Bits& b) {return b.flag()?2+b.get(1):0;}
int coordinateDelta(Bits& b) {return int(b.get(3)^4)-4;}
void basic(Bits& b,ObjectProperties& o,const ObjectProperties* previous) {
    o.gainDb=0;
    o.priority=1;
    if (b.flag()) return;
    auto fields=prefix(b);
    if (fields!=3) {
        unsigned gain=prefix(b);
        if (!gain) {
            unsigned v=b.get(6);
            o.gainDb=(v<15?15.:14.)-v;
        } else if (gain==2) o.gainDb=-std::numeric_limits<double>::infinity();
        else {require(previous);o.gainDb=previous->gainDb;}
    }
    if (fields) o.priority=b.get(5)/31.;
}
void other(Bits& b,ObjectProperties& o,const OamdTables& t) {
    auto mask=b.flag()?0:b.get(4);
    o.width={};
    if (mask&1) {
        if (b.flag()) for (auto& x:o.width) x=b.get(5)/31.;
        else o.width.fill(b.get(5)/31.);
    }
    o.screen=0;o.depth=1;o.distance=1;
    if (mask&2) {o.screen=(b.get(3)+1)/8.;o.depth=std::ldexp(1.,int(b.get(2))-2);}
    if (mask&4) o.distance=b.flag()?std::numeric_limits<double>::infinity():t.distance[b.get(4)];
    if (mask&8) {
        unsigned mode=b.get(2);
        require(mode!=3);
        if (!mode) o.divergence=t.shortDiv[b.get(2)];
        if (mode==2) {
            auto index=b.get(6);
            require(index);
            o.divergence=t.divergence[index];
        }
    } else o.divergence=0;
}
}
std::vector<ObjectTime> OamdReader::timing(Bits& b,const OamdTables& table) {
    unsigned offset=prefix(b);
    if (offset==2) {
        auto code=prefix(b);
        offset=code==0?16:code==2?8:24;
    } else if (offset==3) offset=b.get(5);
    std::vector<ObjectTime> result(b.get(3));
    for (auto& time:result) {
        time.sample=offset+32*b.get(6);
        unsigned code=b.get(2);
        if (code==3) time.ramp=b.flag()?table.duration[b.get(4)]:b.get(11);
        else time.ramp=code==2?1536:code*512;
    }
    return result;
}
void OamdReader::info(Bits& b,const OamdTables& t,State& s,bool fresh,bool dynamic,
                       const ObjectProperties* preceding) {
    bool inactive=b.flag();
    if (fresh || inactive) s={};
    auto& o=s.properties;
    o.active=!inactive;
    bool position=false;
    if (o.active) {
        if (fresh || !b.flag()) basic(b,o,preceding);
        if (dynamic && (fresh || !b.flag())) {
            auto mask=(!fresh && b.flag())?b.get(3):7u;
            if (mask&1) {
                position=true;
                if (!fresh && b.flag()) {
                    for (int& v:s.coord) v+=coordinateDelta(b);
                } else {
                    s.coord[0]=int(b.get(6));s.coord[1]=int(b.get(6));
                    int sign=b.flag()?1:-1;
                    s.coord[2]=sign*int(b.get(4));
                }
                for (unsigned j=0;j<3;++j)
                    s.coord[j]=std::clamp(s.coord[j],j==2?-15:0,j==2?15:62);
            }
            if (mask&2) {
                const unsigned flags=b.flag()?0:b.get(3);
                o.zone=(flags&4)?b.get(3):0;
                require(o.zone!=7);
                o.snap=flags&1;o.elevation=!(flags&2);
            }
            if (mask&4) other(b,o,t);
        }
    }
    int fine[3]{};
    o.noTrim=false;o.noTracking=false;o.headphone.reset();
    if (b.flag()) {
        auto extra=b.take((1+b.get(4))*8);
        o.noTrim=extra.flag();
        if (!inactive && dynamic && extra.flag()) {
            unsigned fields=extra.get(3);
            for (unsigned j=0;j<3;++j) if (fields&(4>>j)) {
                int sign=extra.flag()?-1:1;
                fine[j]=sign*(1+int(extra.get(1)));
                position=true;
            }
        }
        if (extra.flag()) {o.headphone=extra.get(2);o.noTracking=extra.flag();}
    }
    if (position) {
        o.x=std::clamp((s.coord[0]+.2*fine[0])/62,0.,1.);
        o.y=std::clamp((s.coord[1]+.2*fine[1])/62,0.,1.);
        o.z=std::clamp((s.coord[2]+.2*fine[2])/15,-1.,1.);
    }
}
ObjectUpdates OamdReader::single(const OamdTables& table,Bits& b,std::span<const ObjectTrack> tracks,
                                 std::span<const ObjectTime> times,bool independent,const ObjectCommon& shared,
                                 std::optional<ObjectChoice> choice) {
    require(tracks.size()<=128 && times.size()<=7 && shared.extra.size()<=4096);
    if (independent) state.assign(tracks.size(),{});
    require(state.size()==tracks.size());
    ObjectUpdates result{shared,{},0};
    for (auto time:times) result.blocks.push_back({time,std::vector<ObjectProperties>(tracks.size())});
    for (unsigned i=0;i<tracks.size();++i) for (unsigned j=0;j<times.size();++j) {
        auto& props=result.blocks[j].objects;
        info(b,table,state[i],independent && !j,tracks[i].anchor==Anchor::Dynamic,i?&props[i-1]:nullptr);
        props[i]=state[i].properties;
    }
    if (choice) applyAlternatives(b,tracks,result,*choice);
    result.endBit=b.position();
    return result;
}
ObjectUpdates OamdReader::stream(const OamdTables& table,Bytes data,std::span<const ObjectTrack> tracks,
                                 bool independent) {
    Bits b(data);
    if (independent) common={};
    if (b.flag()) common=commonData(b);
    std::vector<ObjectTime> times;
    if (b.flag()) {
        times=timing(b,table);
        require(!independent || !times.empty());
    }
    require(tracks.size()<=128);
    std::vector<ObjectTrack> direct;
    for (auto& t:tracks) if (!t.coupled) direct.push_back(t);
    return single(table,b,direct,times,independent,common);
}
}
