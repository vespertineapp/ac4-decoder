#include "movie_fixture.hpp"
using namespace test;

TEST(movie_offsets_and_duration) {
    for (bool wide : {false,true}) for (bool fixed : {false,true})
    for (unsigned rate : {3,13}) for (bool all : {false,true}) {
        auto data=fixture(wide,fixed,rate,all);
        auto m=movie(data);
        CHECK(m.info.rate==rate && m.samples.size()==3 && m.timescale==(rate==3?240000:48000));
        size_t end=0;
        for (unsigned i=0;i<3;++i) {
            const auto& s=m.samples.at(i);
            auto f=parse(Bytes(data).subspan(s.offset,s.size));
            CHECK(f.sequence==i && f.independent==s.independent && (s.independent==(i!=1||all)));
            CHECK(s.delta==(rate==3?8008:2048));
            if (i!=0) CHECK(s.offset==end+(i==2));
            end=s.offset+s.size;
        }
        CHECK(end==field(data,"moov",-4));
    }
}
TEST(movie_truncation_and_size) {
    auto data=fixture(true);
    CHECK(movie(data).samples.size()==3);
    for (size_t n=0;n<data.size();++n) rejects([&]{movie(Bytes(data).first(n));});
    for (auto name : {"moov","trak","mdia","minf","stbl","stsd","ac-4","dac4","mdat","dref","url "}) {
        for (unsigned n : {2u,7u,0xffffffffu}) {
            auto bad=data;
            set(bad,name,-4,n);
            rejects([&]{movie(bad);});
        }
    }
}
TEST(movie_inconsistent_tables) {
    auto data=fixture();
    CHECK(movie(data).samples.size()==3);
    struct Broken { const char* name; int delta; unsigned value; };
    for (auto fault : {
        Broken{"stsz",12,0xffffffff}, Broken{"stsz",16,0}, Broken{"stco",12,0},
        Broken{"stco",16,28}, Broken{"stco",16,0xfffffff0}, Broken{"stsc",12,0},
        Broken{"stsc",16,0}, Broken{"stsc",20,2}, Broken{"stsc",24,1},
        Broken{"stts",12,2}, Broken{"stts",16,2049}, Broken{"stss",16,2},
        Broken{"stss",12,0}, Broken{"url ",4,0}, Broken{"dac4",0,0},
        Broken{"mdhd",16,44100}, Broken{"stsz",24,0x1000000}, Broken{"hdlr",12,0},
        Broken{"ac-4",8,2}, Broken{"stsd",8,100}, Broken{"smhd",0,0}}) {
        auto bad=data;
        set(bad,fault.name,fault.delta,fault.value);
        rejects([&]{movie(bad);});
    }
    auto bad=fixture(true);
    set(bad,"co64",12,0xffffffff);
    rejects([&]{movie(bad);});
}
