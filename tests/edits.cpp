#include "movie_reader_fixture.hpp"
#include <random>
using namespace test;
namespace {
Data withEdit(bool v1,unsigned rate,unsigned start,unsigned duration,unsigned timescale=1000) {
    auto file=fixture(false,false,rate);
    auto pos=field(file,"moov",-4),track=field(file,"trak",-4);
    auto head=Data(file.begin(),file.begin()+pos);
    auto body=Data(file.begin()+track+8,file.end());
    auto entry=v1?words({0x1000000,1,0,duration,0,start,65536}):words({0,1,duration,start,65536});
    auto edits=box("edts",box("elst",entry));
    auto header=box("mvhd",words({0,0,0,timescale,200,0}));
    return join({head,box("moov",join({header,box("trak",join({edits,body}))}))});
}
}
TEST(single_edit_duration) {
    for (bool v1:{true,false}) for (unsigned rate:{3,13}) {
        auto bytes=withEdit(v1,rate,rate==3?650:130,95);
        auto m=movie(bytes);
        CHECK(m.edit && m.edit->start==130 && m.edit->length==4560);
        MovieProbe p{bytes};
        auto read=movieReader(p.reader());
        CHECK(read.edit && read.edit->start==130 && read.edit->length==4560);
        for (size_t k=0;k<bytes.size();++k) rejects([&]{movie(Bytes(bytes).first(k));});
        auto fast=bytes;
        set(fast,"elst",v1?28:20,131072);
        rejects([&]{movie(fast);});
        for (unsigned k=0;k<bytes.size()*8;++k) {
            auto d=bytes;
            d[k/8]^=1<<(k%8);
            try {movie(d);} catch(Error) {}
        }
    }
    std::mt19937 rng(203);
    auto original=withEdit(false,13,130,95);
    for (unsigned j=0;j<2500;++j) {
        auto d=original;
        for (size_t i=field(original,"elst");i<d.size();++i) d[i]=uint8_t(rng());
        try {movie(d);} catch(Error) {}
    }
    CHECK(!movie(fixture()).edit);
    rejects([]{movie(withEdit(false,13,9999,95));});
    rejects([]{movie(withEdit(true,13,0,0xffffffff));});
    rejects([]{movie(withEdit(false,13,0,1,0));});
    rejects([]{movie(withEdit(false,3,1,2));});
}
TEST(edit_end_rounded_up) {
    // 6144 samples are 76.8 ticks at 600 a second. 77 ticks end 16 samples
    // late, which is the writer's rounding. 78 ticks are a real overrun.
    for (bool v1:{false,true}) {
        auto bytes=withEdit(v1,13,0,77,600);
        auto m=movie(bytes);
        CHECK(m.edit && m.edit->start==0 && m.edit->length==6144 && m.edits.front().length==6144);
        MovieProbe p{bytes};
        CHECK(movieReader(p.reader()).edit->length==6144);
        m=movie(withEdit(v1,13,80,76,600));
        CHECK(m.edit->start==80 && m.edit->length==6064);
        CHECK(movie(withEdit(v1,13,0,76,600)).edit->length==6080);
        rejects([&]{movie(withEdit(v1,13,0,78,600));});
        rejects([&]{movie(withEdit(v1,13,80,77,600));});
        rejects([&]{movie(withEdit(v1,13,6144,1,600));});
    }
}
TEST(edit_sequence_bounds) {
    auto make=[](bool wide,unsigned second,unsigned n) {
        auto file=fixture(false,false,13);
        auto pos=field(file,"moov",-4),track=field(file,"trak",-4);
        auto head=Data(file.begin(),file.begin()+pos);
        auto body=Data(file.begin()+track+8,file.end());
        auto entry=wide?words({0x1000000,n,0,3,~0u,~0u,65536,0,22,0,second,65536,0,5,0,7,65536}):
                        words({0,n,3,~0u,65536,22,second,65536,5,7,65536});
        auto edits=box("edts",box("elst",entry));
        auto header=box("mvhd",words({0,0,0,1000,30,0}));
        return join({head,box("moov",join({header,box("trak",join({edits,body}))}))});
    };
    for (bool wide:{false,true}) {
        auto d=make(wide,1200,3);
        auto m=movie(d);
        MovieProbe p{d};
        auto read=movieReader(p.reader());
        CHECK(read.edits.size()==3 && read.edits[0].empty && read.edits[1].start==1200 &&
              read.edits[2].start==7 && read.edits[2].length==240);
        CHECK(!m.edit && m.edits.size()==3 && m.edits[0].empty);
        CHECK(m.edits[0].length==144 && !m.edits[1].empty);
        CHECK(m.edits[1].start==1200 && m.edits[1].length==1056 && m.edits[2].start==7);
        for (unsigned n:{0u,2u,4u,~0u}) rejects([&]{movie(make(wide,1200,n));});
        rejects([&]{movie(make(wide,99999,3));});
        rejects([&]{movie(make(wide,~1u,3));});
        for (unsigned k=0;k<d.size();++k) rejects([&]{movie(Bytes(d).first(k));});
        for (unsigned k=0;k<d.size()*8;++k) {
            Data corrupt=d;
            corrupt[k/8]^=128>>(k%8);
            try {movie(corrupt);} catch (Error) {}
        }
        std::mt19937 random(132);
        for (unsigned j=0;j<1500;++j) {
            auto corrupt=d;
            for (size_t k=field(d,"elst")+4;k<field(d,"mdia",-4);++k) corrupt[k]=random();
            try {movie(corrupt);} catch (Error) {}
        }
    }
}
