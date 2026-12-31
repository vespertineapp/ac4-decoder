#include "check.hpp"
#include "metadata.hpp"
#include <cmath>
using namespace test;
namespace {
void mark(Writer& w,unsigned n,unsigned v) {w.put(1,1); w.put(n,v);}
void fields(Writer& w,bool version) {
    w.put(2,0); w.put(4,2); w.put(2,0);
    for (unsigned i=0;i<6;++i) {
        mark(w,11,780+5*i);
        if (i==1) w.put(3,2);
    }
    w.put(4,9);w.put(1,1);mark(w,11,50);
    mark(w,10,120);w.put(3,0);
    mark(w,11,823);mark(w,11,935);
    if (version) mark(w,8,136);
    mark(w,5,3);w.put(3,0);
}
void gains(Writer& w,bool version) {
    w.put(1,1);w.put(3,6);w.put(3,4);
    if (!version) mark(w,5,3);
    mark(w,3,2); w.put(3,7);
    if (!version) mark(w,5,31);
    mark(w,5,11);w.put(2,1);
}
template<class F> void damage(const Data& data,F parse) {
    for (unsigned i=0;i<data.size();++i) rejects([&]{parse(Bytes(data).first(i));});
    auto probe=[&](const Data& d) {
        try {auto packet=parse(d);CHECK(packet.end<=d.size()*8);}
        catch (Error) {}
    };
    for (unsigned i=0;i<data.size()*8;++i) {
        auto x=data;
        x[i/8]^=128>>(i%8);
        probe(x);
    }
    unsigned seed=193;
    for (unsigned i=0;i<1000;++i) {
        Data x(i%70);
        for (auto& b:x) b=(seed=seed*1664525u+1013904223u)>>24;
        probe(x);
    }
}
}
TEST(loudness_and_mix) {
    for (bool modern:{false,true}) {
        Writer w;
        if (modern) w.put(1,0);
        w.put(7,96);
        if (!modern) w.put(1,1);
        w.put(1,1);fields(w,modern);
        if (modern) {
            w.put(5,1);w.put(3,0);gains(w,true);
            mark(w,5,3);mark(w,5,31);
        } else {
            gains(w,false);
            w.put(9,0); w.put(7,2);w.put(4,0);
        }
        auto parse=[&](Bytes bytes){return modern?presentationMetadata(bytes,4):audioMetadata(bytes,4,0);};
        auto packet=parse(w.data);
        CHECK(packet.end==w.count && packet.toolBits==(modern?1:2));
        auto& l=packet.level;
        CHECK(l.dialnorm==-24 && l.relative==-24.4 && l.speech==-23.9);
        CHECK(l.range==12 && l.truePeak==-22.4 && l.momentary==-20.1);
        CHECK(l.boundary==8 && l.offset==50 && l.end);
        CHECK(l.realTime==(modern?2:0));
        CHECK(packet.mix.preferred==1);
        CHECK(std::abs(packet.mix.leftRight.center-.5)<1e-12);
        CHECK(packet.mix.matrix.surround==0 && packet.mix.leftRight.correction==6);
        CHECK(packet.mix.matrix.correction==0 && packet.mix.lfeDb==-5.5);
        CHECK(l.gain(-30)==.5);
        damage(w.data,parse);
    }
}
TEST(stereo_matrix) {
    MixInfo ctl;
    ctl.leftRight.center=.5;
    ctl.leftRight.surround=1;
    ctl.leftRight.correction=-6;
    ctl.lfeDb=0;
    for (unsigned mode=0;mode<=10;++mode) for (bool base:{false,true}) {
        unsigned n=mode<=2?mode+1:(mode<=4?5:7)+(1-mode%2);
        std::vector<float> frame;
        for (unsigned i=0;i<n;++i) frame.push_back(i+1.f);
        for (unsigned method=1;method<=3;++method) {
            auto out=stereoMix(frame,mode,base,ctl,method);
            CHECK(out.size()==2);
            if (mode<=1) { CHECK(std::abs(out[0]-(mode?1:std::sqrt(.5)))<1e-6);continue; }
            const double bass=(n==6 || n==8)?n:0;
            for (unsigned side=0;side<2;++side) {
                double front=1.+side,s=mode>2?4.+side:0,other=mode>2?5.-side:0;
                if (mode>4) {
                    if (base || mode<=6) {s=(s+6+side)/std::sqrt(2.);other=(other+7-side)/std::sqrt(2.);}
                    else front+=(6+side)/std::sqrt(2.);
                }
                double y=(front+1.5+s+bass)*.5;
                if (method>=2) {
                    const double delta=method==2?s+other:s*std::pow(10.,.09)+other*std::pow(10.,-.16);
                    y=front+bass+(3+(side?delta:-delta))/std::sqrt(2.);
                }
                CHECK(std::abs(out[side]-y)<2e-6);
            }
        }
    }
}
