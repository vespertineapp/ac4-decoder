#include "check.hpp"
#include "music.hpp"
#include <fstream>
#include <cmath>
using namespace test;
TEST(presentation_choice) {
    auto data=[](const char* name) {
        std::ifstream f(name,std::ios::binary);
        return Data(std::istreambuf_iterator<char>(f),{});
    };
    auto books=data(".build/books"),qmf=data(".build/qmf"),aspx=data(".build/aspx"),md=data(".build/metadata");
    auto create=[&]{return Music(books,qmf,aspx);};
    std::ifstream f(".build/dual",std::ios::binary);
    Data frames[7];
    for (auto& frame:frames) {
        uint16_t length;
        CHECK(f.read(reinterpret_cast<char*>(&length),2));
        frame.resize(length);
        CHECK(f.read(reinterpret_cast<char*>(frame.data()),length));
    }
    std::vector<float> expected(8*12288);
    CHECK(f.read(reinterpret_cast<char*>(expected.data()),4*expected.size()));
    for (unsigned id=1;id<=2;++id) {
        auto decoder=create();
        decoder.selectId(id);
        decoder.configure(md,{});
        unsigned n=id==1?2:6;
        for (unsigned j=0;j<6;++j) {
            auto output=decoder.decode(frames[j]);
            CHECK(output.size()==n*2048 && decoder.channelCount()==n);
            CHECK(decoder.presentation().id==id && decoder.sampleRate()==48000);
            CHECK(decoder.presentation().preVirtualized==(id==1 && j<5));
            CHECK(decoder.metadata().immersive==(id==1 && j<5));
            CHECK(decoder.metadata().level.dialnorm==(id==1?-24:-26));
            if (j>=2) for (unsigned c=0;c<n;++c) {
                double peak=0,delta=0;
                for (unsigned i=0;i<2048;++i) {
                    double target=expected[(c+(id==1?0:2))*12288+j*2048+i-1313];
                    peak=std::max(peak,std::abs(target));
                    delta=std::max(delta,std::abs(target-output[i*n+c]));
                }
                CHECK(peak>0 && delta<peak*.004);
            }
        }
        rejects([&]{decoder.selectIndex(0);});
        rejects([&]{decoder.decode(frames[6]);});
    }
    auto second=create();
    second.selectIndex(1);
    CHECK(second.decode(frames[0]).size()==12288);
    rejects([&]{second.decode(frames[1]);});
    rejects([&]{create().decode(frames[0]);});
    rejects([&]{auto bad=create();bad.selectIndex(2);bad.decode(frames[0]);},Error::range);
    rejects([&]{auto bad=create();bad.selectId(3);bad.decode(frames[0]);},Error::range);
    rejects([&]{auto bad=create();bad.selectId(1);bad.decode(frames[6]);},Error::unsupported);
}
