#include "check.hpp"
#include "music.hpp"
#include <cmath>
#include <fstream>
#include <random>
using namespace test;
namespace {
Data legacyFile(const char* path) {
    std::ifstream f(path,std::ios::binary);
    CHECK(f);
    return Data(std::istreambuf_iterator<char>(f),{});
}
}
TEST(legacy_dialogue_and_associated) {
    auto b=legacyFile(".build/books"),q=legacyFile(".build/qmf"),a=legacyFile(".build/aspx");
    auto metadata=legacyFile(".build/metadata");
    std::ifstream f(".build/legacy-mix",std::ios::binary);
    std::vector<double> wave(10240);
    f.seekg(-std::streamoff(wave.size()*8),std::ios::end);
    CHECK(f.read(reinterpret_cast<char*>(wave.data()),wave.size()*8));
    f.seekg(0);
    for (unsigned n:{2,6}) for (unsigned config:{0,2,3})
        for (unsigned angle:{220,0,20}) for (bool mismatch:{false,true}) {
        std::vector<Data> frames;
        for (unsigned i=0;i<5;++i) {
            uint16_t size{};
            CHECK(f.read(reinterpret_cast<char*>(&size),2));
            auto& raw=frames.emplace_back(size);
            CHECK(f.read(reinterpret_cast<char*>(raw.data()),size));
            auto header=parse(raw);
            CHECK(header.presentations[0].config==config && header.groups.size()==2+(config==3));
        }
        bool dialogue=config!=2,associated=config!=0;
        std::vector<double> line(n+dialogue+associated);
        CHECK(f.read(reinterpret_cast<char*>(line.data()),line.size()*8));
        for (bool adjust:{false,true}) {
            Music m(b,q,a);
            if (adjust) {
                PlaybackOptions opts;
                opts.target=-30;
                opts.dialogueDb=10;
                opts.associatedDb=-9;
                m.configure(metadata,opts);
            }
            std::vector<float> out;
            for (auto& raw:frames) out=m.decode(raw);
            CHECK(m.channelCount()==n && out.size()==n*2048);
            if (adjust) CHECK(m.metadata().level.dialnorm==(dialogue && mismatch?-26:-24));
            for (unsigned c=0;c<n;++c) {
                auto gain=[](double db){return std::pow(10.,db/20);};
                double value=line[c];
                if (dialogue) {
                    const double weight=angle==220?c==0:angle==20?c==1:n==2?.5:c==2;
                    value+=line[n]*weight*gain(adjust?6:0);
                }
                if (adjust && !(mismatch && dialogue)) value*=gain(-6);
                if (associated) {
                    value*=gain(c<=1?-12:c==2?-9:-3);
                    if (c==1) value+=line.back()*gain(adjust?-12:0);
                }
                double peak=0,error=0;
                for (unsigned j=0;j<2048;++j) {
                    double y=wave[8192+j-1313]*value;
                    error=std::max(error,std::abs(out[j*n+c]-y));
                    peak=std::max(peak,std::abs(y));
                }
                CHECK(error<peak*.005+1e-12);
            }
        }
    }
}
TEST(legacy_mix_damage) {
    auto b=legacyFile(".build/books"),q=legacyFile(".build/qmf"),a=legacyFile(".build/aspx");
    Music initial(b,q,a);
    std::ifstream f(".build/legacy-mix",std::ios::binary);
    Data raw;
    for (unsigned j=0;j<=60;++j) {
        if (j && !(j%5)) f.seekg(24,std::ios::cur);
        uint16_t size{};
        CHECK(f.read(reinterpret_cast<char*>(&size),2));
        raw.resize(size);
        CHECK(f.read(reinterpret_cast<char*>(raw.data()),size));
    }
    CHECK(parse(raw).presentations[0].config==3);
    auto probe=[&](Bytes bytes) {
        Music m(initial);
        try {for (auto x:m.decode(bytes)) CHECK(std::isfinite(x));} catch (Error) {}
    };
    for (unsigned i=0;i<raw.size();++i) rejects([&]{auto m=initial;m.decode(Bytes(raw).first(i));});
    for (unsigned i=0;i<8*raw.size();++i) {
        auto bad=raw;
        bad[i/8]^=128>>(i%8);
        probe(bad);
    }
    std::mt19937 seed(312);
    for (unsigned j=0;j<1000;++j) {
        Data bytes(seed()%192);
        for (auto& x:bytes) x=seed();
        probe(bytes);
    }
}
