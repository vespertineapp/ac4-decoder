#include "music.hpp"
#include "check.hpp"
#include <cmath>
#include <fstream>
#include <random>
using namespace test;
namespace {
Data highFile(const char* name) {
    std::ifstream f(name,std::ios::binary);
    CHECK(f.good());
    return Data(std::istreambuf_iterator<char>(f),{});
}
}
TEST(high_frequency_controls) {
    const auto books=highFile(".build/books"),qmf=highFile(".build/qmf");
    const auto aspx=highFile(".build/aspx"),controls=highFile(".build/metadata");
    const auto raw=highFile(".build/grouped-192");
    Music controlled(books,qmf,aspx);
    PlaybackOptions options;
    options.target=-32;
    options.stereo=1;
    controlled.configure(controls,options);
    auto out=controlled.decode(raw);
    CHECK(controlled.metadata().level.dialnorm==-26 && controlled.sampleRate()==192000);
    CHECK(out.size()==2*8192 && controlled.channelCount()==2);
    std::array<double,8192> unprocessed;
    std::ifstream expected(".build/grouped-192-expected",std::ios::binary);
    CHECK(expected.read(reinterpret_cast<char*>(unprocessed.data()),sizeof(unprocessed)));
    for (unsigned t=0;t<8192;++t) for (unsigned c=0;c<2;++c)
        CHECK(std::abs(double(out[2*t+c])-std::sqrt(.125)*unprocessed[t])<1e-8);
    options.dynamics=true;
    Music dynamics(books,qmf,aspx);
    dynamics.configure(controls,options);
    rejects([&]{dynamics.decode(raw);},Error::unsupported);
}
TEST(high_frequency_mutations) {
    const auto books=highFile(".build/books"),qmf=highFile(".build/qmf"),aspx=highFile(".build/aspx");
    const auto raw=highFile(".build/grouped-192");
    const auto header=parse(raw);
    CHECK(header.streams.size()==3 && header.groups.size()==1);
    Music initial(books,qmf,aspx);
    auto attempt=[&](Bytes data) {
        try {
            Music decoder(initial);
            auto pcm=decoder.decode(data);
            CHECK(pcm.size()<=8192*24);
            for (float x:pcm) CHECK(std::isfinite(x));
        } catch (Error) {}
    };
    for (size_t n=0;n<raw.size();++n) rejects([&]{Music m(initial);m.decode(Bytes(raw).first(n));});
    for (size_t b=0;b<raw.size()*8;++b) {
        auto data=raw;
        data[b/8]^=128>>(b%8);
        attempt(data);
    }
    std::mt19937 rng(4864);
    for (unsigned n=0;n<600;++n) {
        auto data=raw;
        for (unsigned j=0;j<header.streams[1].size;++j)
            data[header.streams[1].offset+j]=rng();
        attempt(data);
    }
}
TEST(high_frequency_multi_element) {
    const auto books=highFile(".build/books"),qmf=highFile(".build/qmf");
    const auto aspx=highFile(".build/aspx"),controls=highFile(".build/metadata");
    std::array<double,8192> tone;
    std::ifstream expected(".build/grouped-192-expected",std::ios::binary);
    CHECK(expected.read(reinterpret_cast<char*>(tone.data()),sizeof(tone)));
    for (bool separate:{false,true}) {
        auto raw=highFile(separate?".build/grouped-pair":".build/grouped-shared");
        auto header=parse(raw);
        CHECK(header.groups.size()==1+unsigned(separate) && header.streams.size()==5);
        Music initial(books,qmf,aspx);
        PlaybackOptions opt;
        opt.target=-32;
        initial.configure(controls,opt);
        auto decode=[&](Bytes input) {
            Music m(initial);
            return m.decode(input);
        };
        auto x=decode(raw);
        double gain=separate?(1+std::pow(10.,-.3))/4:.5;
        CHECK(x.size()==tone.size());
        for (unsigned j=0;j<x.size();++j) CHECK(std::abs(x[j]-gain*tone[j])<1e-8);
        for (unsigned n=0;n<raw.size();++n) rejects([&]{decode(Bytes(raw).first(n));});
        std::mt19937 seed(4192);
        for (unsigned j=0;j<8*header.tocBytes+500;++j) {
            auto data=raw;
            if (j<8*header.tocBytes) data[j/8]^=128>>(j%8);
            else for (unsigned k=0;k<header.tocBytes;++k) data[k]=seed();
            try {
                auto y=decode(data);
                for (float value:y) CHECK(std::isfinite(value));
            } catch (Error) {}
        }
    }
    for (auto name:{".build/grouped-collision",".build/grouped-mismatch"}) {
        Music m(books,qmf,aspx);
        rejects([&]{m.decode(highFile(name));});
    }
}
