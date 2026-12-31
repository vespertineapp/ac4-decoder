#include "movie_fixture.hpp"
using namespace test;
namespace {
Data fragmented(bool defaults) {
    auto file=fixture();
    auto range=[&](const char* a,const char* b){
        return Data(file.begin()+field(file,a,-4),file.begin()+field(file,b,-4));
    };
    auto stbl=box("stbl",join({range("stsd","stsz"),box("stts",words({0,0})),
        box("stsz",words({0,0,0})),box("stsc",words({0,0})),box("stco",words({0,0}))}));
    auto minf=box("minf",join({range("smhd","stbl"),stbl}));
    auto mdia=box("mdia",join({range("mdhd","minf"),minf}));
    auto tkhd=box("tkhd",join({words({3,0,0,9}),Data(68)}));
    auto trak=box("trak",join({tkhd,mdia}));
    auto trex=box("trex",words({0,9,1,2048,0,65536}));
    auto init=box("moov",join({trak,box("mvex",trex)}));
    auto result=join({range("ftyp","mdat"),init});
    for (unsigned i=0;i<2;++i) {
        Writer w;
        w.prefix(0,13,2*i,0);
        auto a=w.finish({1});
        Writer z;
        z.prefix(0,13,2*i+1,0,0,true,-1,false);
        auto b=z.finish({1});
        auto tfhd=defaults ? box("tfhd",words({0x20018,9,2048,unsigned(a.size())}))
                           : box("tfhd",words({0x20000,9}));
        auto tfdt=box("tfdt",words({0x1000000,0,i*4096}));
        auto n=unsigned(a.size());
        auto trun=defaults ? box("trun",words({5,2,0,0}))
                           : box("trun",words({0x701,2,0,2048,n,0,2048,n,65536}));
        auto moof=box("moof",join({box("mfhd",words({0,i+1})),box("traf",join({tfhd,tfdt,trun}))}));
        set(moof,"trun",12,unsigned(moof.size()+8));
        result=join({result,moof,box("mdat",join({a,b}))});
    }
    return result;
}
}
TEST(fragmented_movie) {
    for (bool defaults : {true,false}) {
        auto file=fragmented(defaults);
        auto m=movie(file);
        CHECK(m.samples.size()==4);
        for (unsigned i=0;i<4;++i) {
            auto s=m.samples.at(i);
            CHECK(s.independent==(i%2==0) && s.delta==2048);
            CHECK(parse(Bytes(file).subspan(s.offset,s.size)).sequence==i);
        }
        for (auto n : {1,2,7,8,9}) {
            rejects([&]{movie(Bytes(file).first(file.size()-n));});
        }
    }
}
TEST(fragment_errors) {
    auto ok=fragmented(true);
    CHECK(movie(ok).samples.size()==4);
    struct Broken { const char* name; int delta; unsigned value; };
    for (auto fault : {Broken{"tfhd",8,8}, Broken{"tfhd",12,0}, Broken{"trun",8,0xffffffff},
                       Broken{"trun",12,0x80000000}, Broken{"trun",16,65536}, Broken{"tfdt",12,500},
                       Broken{"trex",12,2}, Broken{"trun",4,0x405}, Broken{"tfhd",4,0x30018},
                       Broken{"stsz",12,1}, Broken{"moof",-4,7}}) {
        auto bad=ok;
        set(bad,fault.name,fault.delta,fault.value);
        try { rejects([&]{movie(bad);}); }
        catch (const std::exception&) {
            throw std::runtime_error(std::string("accepted damaged ")+fault.name+" field "+std::to_string(fault.delta));
        }
    }
}
