#include "check.hpp"
#include "music.hpp"
#include <fstream>
#include <cmath>
using namespace test;
TEST(three_channel_dialogue) {
    auto load=[](const char* path) {
        std::ifstream f(path,std::ios::binary);
        return Data(std::istreambuf_iterator<char>(f),{});
    };
    auto b=load(".build/books"),q=load(".build/qmf"),a=load(".build/aspx");
    std::ifstream f(".build/dialogue-selector",std::ios::binary);
    std::vector<double> wave(10240);
    CHECK(f.read(reinterpret_cast<char*>(wave.data()),wave.size()*8));
    for (bool modern:{false,true}) for (unsigned selector=0;selector<4;++selector) {
        Music m(b,q,a);
        std::vector<float> pcm;
        for (unsigned i=0;i<5;++i) {
            uint16_t size;
            CHECK(f.read(reinterpret_cast<char*>(&size),2) && size<1000);
            Data raw(size);
            CHECK(f.read(reinterpret_cast<char*>(raw.data()),size));
            auto h=parse(raw);
            CHECK(h.groups.size()==2 && h.groups[1].audio[0].channelMode==2);
            CHECK(h.version==2*unsigned(modern));
            pcm=m.decode(raw);
        }
        CHECK(pcm.size()==6*2048);
        for (unsigned c=0;c<6;++c) {
            double level;
            CHECK(f.read(reinterpret_cast<char*>(&level),8));
            double peak=0,diff=0;
            for (unsigned j=0;j<2048;++j) {
                double y=wave[8192+j-1313]*level;
                peak=std::max(peak,std::abs(y));
                diff=std::max(diff,std::abs(y-pcm[6*j+c]));
            }
            CHECK(diff<.005*peak+1e-12);
        }
    }
}
TEST(selector_changes) {
    auto load=[](const char* path) {
        std::ifstream f(path,std::ios::binary);
        return Data(std::istreambuf_iterator<char>(f),{});
    };
    auto b=load(".build/books"),q=load(".build/qmf"),a=load(".build/aspx");
    Music m(b,q,a);
    std::ifstream f(".build/selector-changes",std::ios::binary);
    std::vector<double> wave(10240);
    CHECK(f.read(reinterpret_cast<char*>(wave.data()),wave.size()*8));
    double levels[5][6]{};
    for (unsigned i=0;i<5;++i) {
        uint16_t size;
        CHECK(f.read(reinterpret_cast<char*>(&size),2) && size<1000);
        Data raw(size);
        CHECK(f.read(reinterpret_cast<char*>(raw.data()),size));
        CHECK(f.read(reinterpret_cast<char*>(levels[i]),6*8));
        auto pcm=m.decode(raw);
        CHECK(pcm.size()==2048*6);
        if (i<2) continue;
        for (unsigned c=0;c<6;++c) {
            double peak=0,diff=0;
            for (unsigned j=0;j<2048;++j) {
                double y=wave[i*2048+j-1313]*levels[i-1][c];
                peak=std::max(peak,std::abs(y));
                diff=std::max(diff,std::abs(y-pcm[6*j+c]));
            }
            CHECK(diff<.005*peak+1e-12);
        }
    }
}
