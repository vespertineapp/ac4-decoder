#include "check.hpp"
#include "oamd.hpp"
#include <fstream>
#include <cmath>
using namespace test;
using detail::Bits;
namespace {
Data book() {
    std::ifstream f(".build/oamd",std::ios::binary);
    return Data(std::istreambuf_iterator<char>(f),{});
}
Writer updates(unsigned ramp) {
    Writer w;
    w.put(1,1);w.put(1,0);w.put(5,21); w.put(2,2);
    w.put(1,1);w.put(4,10);w.put(3,2);
    w.put(6,0);w.put(3,7);w.put(4,ramp);
    w.put(6,20);w.put(3,6);w.put(11,72);
    w.put(2,0);w.put(2,2);w.put(1,0);w.put(6,20);w.put(5,12);
    w.put(6,31);w.put(6,62);w.put(1,0);w.put(4,8);
    w.put(1,0);w.put(3,5);w.put(3,1);
    w.put(1,0);w.put(4,15);w.put(1,0);w.put(5,31);
    w.put(3,3);w.put(2,2);w.put(1,0);w.put(4,4);w.put(2,2);w.put(6,32);
    w.put(1,1);w.put(4,1);w.put(2,3);w.put(3,5);w.put(2,1);w.put(2,2);w.put(4,13);w.put(3,0);
    w.put(4,5);w.put(3,1);w.put(1,1);w.put(3,7);w.put(3,3);w.put(3,4);w.put(1,0);
    w.put(2,2);w.put(2,2);
    return w;
}
}
TEST(object_properties) {
    OamdTables tables(book());
    std::vector<ObjectTrack> tracks(2);
    tracks[0].anchor=Anchor::Dynamic;
    tracks[1].anchor=Anchor::Left;
    auto decode=[&](Bytes raw) {
        OamdReader reader;
        return reader.stream(tables,raw,tracks,true);
    };
    for (unsigned code=0;code<16;++code) {
        auto w=updates(code);
        auto frame=decode(w.data);
        CHECK(frame.endBit==w.count && frame.blocks.size()==2);
        CHECK(frame.common.distribute && std::abs(frame.common.screen-2./3)<1e-12);
        auto& a=frame.blocks.front();
        auto& b=frame.blocks.back();
        CHECK(a.time.sample==8 && b.time.sample==648 && b.time.ramp==72);
        if (code==7) CHECK(a.time.ramp==1001);
        if (code==15) CHECK(a.time.ramp==2048);
        auto& x=a.objects.at(0);
        CHECK(x.active && x.gainDb==-6 && x.priority==12./31);
        CHECK(x.snap && x.elevation && x.zone==1 && x.width[1]==1);
        CHECK(x.distance==2.5 && x.divergence==.704833 && x.screen==.5);
        CHECK(x.headphone==2 && x.noTracking && x.noTrim);
        CHECK(std::abs(x.x-31.4/62)<1e-12 && std::abs(x.z+8.2/15)<1e-12);
        auto& y=b.objects.at(0);
        CHECK(y.gainDb==-6 && y.x==30./62 && y.y==1 && y.z==-.8 && y.zone==1);
        CHECK(!a.objects.at(1).active && !b.objects.at(1).active);
        for (unsigned i=0;i<w.data.size();++i) rejects([&]{decode(Bytes(w.data).first(i));});
        auto probe=[&](Data x) {
            try {CHECK(decode(x).endBit<=x.size()*8);} catch (Error) {}
        };
        for (unsigned i=0;i<w.count;++i) {
            auto x=w.data;x[i/8]^=128>>(i%8);probe(x);
        }
        unsigned seed=31*code;
        for (unsigned i=0;i<500;++i) {
            Data x(i%64);
            for (auto& b:x) b=(seed=seed*1664525u+1013904223u)>>24;
            probe(x);
        }
    }
}
