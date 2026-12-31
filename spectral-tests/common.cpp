#include "check.hpp"
#include "oamd.hpp"
#include <random>
using namespace test;
TEST(common_bed_trim) {
    Writer ext;
    ext.put(1,1);ext.put(2,1);ext.put(2,0);ext.put(2,2);
    ext.put(2,0);ext.put(5,31);ext.put(4,0);ext.put(4,4);ext.put(4,15);
    ext.put(5,31);ext.put(5,7);ext.put(2,1);ext.put(7,127);
    ext.put(2,3);ext.put(6,20);ext.put(2,1);ext.put(5,17);ext.put(2,1);
    ext.put(1,1);ext.put(1,1);ext.put(3,7);ext.put(1,1);ext.put(3,0);
    for (unsigned j=0;j<3;++j) {
        ext.put(2,3);ext.put(2,0);ext.put(3,6);ext.put(2,3);ext.put(3,j);
    }
    ext.put(1,1);ext.put(3,4);ext.put(1,1);ext.put(3,2);ext.put(1,1);
    Writer w;
    w.put(3,7);w.extended(1,unsigned(ext.data.size()-1));
    for (auto x:ext.data) w.put(8,x);
    auto parse=[](Bytes x){detail::Bits b(x);return OamdReader::commonData(b);};
    auto info=parse(w.data);
    CHECK(info.warp && info.headphone==2 && info.noTracking);
    CHECK(info.trim[0].center==6 && info.trim[0].height==-36 && info.trim[0].surround==-.75);
    CHECK(info.trim[0].heightBalance==1 && info.trim[0].listenerBalance==-.5);
    CHECK(info.trim[0].mode==2 && info.trim[1].mode==1 && info.trim.back().mode==0);
    CHECK(info.bed.wide==0 && info.bed.combine==1 && info.bed.fold==.5);
    CHECK(info.bed.stereo.lfeDb==-11.5 && info.bed.stereo.preferred==1);
    CHECK(info.bed.routes[1][1].speaker==5 && info.bed.routes[1][1].gain==.25);
    CHECK(info.bed.routes[0][0].speaker==0 && info.bed.routes[0][0].gain==1);
    for (size_t j=0;j<w.data.size();++j) rejects([&]{parse(Bytes(w.data).first(j));});
    std::mt19937 gen(709);
    for (unsigned i=0;i<4096;++i) {
        auto d=w.data;
        if (i<w.count) d[i/8]^=128>>(i%8);
        else for (auto& v:d) v=uint8_t(gen());
        try {parse(d);} catch(Error) {}
    }
}
