#include "check.hpp"
#include "music.hpp"
#include <cmath>
#include <fstream>
#include <random>
using namespace test;
namespace {
Data hybridTable(const char* name) {
    std::ifstream f(std::string(".build/")+name,std::ios::binary);
    CHECK(f);
    return Data(std::istreambuf_iterator<char>(f),{});
}
Data nextHybrid(std::ifstream& f) {
    uint16_t n;
    CHECK(f.read(reinterpret_cast<char*>(&n),2));
    Data bytes(n);
    CHECK(f.read(reinterpret_cast<char*>(bytes.data()),n));
    return bytes;
}
}
TEST(isolated_dialogue_inputs) {
    auto b=hybridTable("books"),q=hybridTable("qmf"),a=hybridTable("aspx"),t=hybridTable("metadata");
    std::ifstream f(".build/hybrid",std::ios::binary);
    std::vector<double> wave(10240);
    f.seekg(-81920,std::ios::end);
    CHECK(f.read(reinterpret_cast<char*>(wave.data()),81920));
    f.seekg(0);
    for (unsigned k=0;k<24;++k) {
        std::vector<Data> frames;
        for (unsigned i=0;i<5;++i) {
            frames.push_back(nextHybrid(f));
            auto head=parse(frames.back());
            CHECK(head.presentations[0].version==k/12);
            CHECK(head.presentations[0].config==((k/6)%2?4:1));
        }
        double expected[2][6];
        CHECK(f.read(reinterpret_cast<char*>(expected),96));
        for (unsigned choice=0;choice<=1;++choice) {
            Music m(b,q,a);
            if (choice) {
                PlaybackOptions opt;
                opt.enhancement=9;
                m.configure(t,opt);
            }
            std::vector<float> last;
            for (const auto& raw:frames) last=m.decode(raw);
            CHECK(last.size()==2048*6 && m.channelCount()==6);
            for (unsigned c=0;c<6;++c) {
                double peak=0,error=0;
                for (unsigned i=0;i<2048;++i) {
                    auto y=wave[8192+i-1313]*expected[choice][c];
                    peak=std::max(peak,std::abs(y));
                    error=std::max(error,std::abs(y-last[6*i+c]));
                }
                CHECK(error<.005*peak+1e-11);
            }
        }
    }
}
TEST(isolated_dialogue_damaged) {
    auto b=hybridTable("books"),q=hybridTable("qmf"),a=hybridTable("aspx"),t=hybridTable("metadata");
    Music initial(b,q,a);
    PlaybackOptions opt;
    opt.enhancement=6;
    initial.configure(t,opt);
    auto probe=[&](Bytes bytes) {
        auto decoder=initial;
        try {for (float x:decoder.decode(bytes)) CHECK(std::isfinite(x));} catch (Error) {}
    };
    std::ifstream f(".build/hybrid",std::ios::binary);
    for (unsigned k=0;k<24;++k) {
        auto raw=nextHybrid(f);
        for (unsigned i=1;i<5;++i) nextHybrid(f);
        f.seekg(96,std::ios::cur);
        if (k!=0 && k!=21) continue;
        for (unsigned j=0;j<raw.size();++j) rejects([&]{auto m=initial;m.decode(Bytes(raw).first(j));});
        for (unsigned j=0;j<8*raw.size();++j) {
            Data bad=raw;
            bad[j/8]^=128>>(j%8);
            probe(bad);
        }
    }
    std::mt19937 seed(301);
    for (unsigned j=0;j<1000;++j) {
        Data bytes(seed()%144);
        for (auto& x:bytes) x=seed();
        probe(bytes);
    }
}

TEST(isolated_slot_alignment) {
    for (unsigned n:{384,512,768,960,1024,1536,1920,2048}) for (unsigned delay:{0,3,6}) {
        AlignedQmf filter(n);
        int index=0;
        for (unsigned frame=0;frame<5;++frame) {
            QmfFrame data{};
            auto slots=std::span(data).first(n/64);
            int current=index-int(delay);
            for (auto& slot:slots) slot.fill(std::max(0,++current));
            CHECK(filter.align(slots,delay));
            for (auto& slot:slots) {
                auto expected=std::max(0,++index-6);
                for (auto sample:slot) CHECK(sample.real()==expected && sample.imag()==0);
            }
            CHECK(!filter.align(slots,2));
            CHECK(!filter.align(slots.subspan(1),delay));
        }
    }
}
TEST(hybrid_with_direct_dynamics) {
    auto b=hybridTable("books"),q=hybridTable("qmf"),a=hybridTable("aspx"),t=hybridTable("metadata");
    std::ifstream f(".build/hybrid-drc",std::ios::binary);
    std::vector<double> wave(10240);
    f.seekg(-81920,std::ios::end);
    CHECK(f.read(reinterpret_cast<char*>(wave.data()),81920));
    f.seekg(0);
    for (unsigned k=0;k<12;++k) {
        std::vector<Data> frames;
        for (unsigned j=0;j<5;++j) frames.push_back(nextHybrid(f));
        double expected[2][6];
        CHECK(f.read(reinterpret_cast<char*>(expected),96));
        for (unsigned flags=0;flags<4;++flags) {
            Music m(b,q,a);
            PlaybackOptions opt;
            opt.dynamics=flags&1;
            opt.enhancement=flags&2?9:0;
            m.configure(t,opt);
            std::vector<float> last;
            for (auto& raw:frames) last=m.decode(raw);
            CHECK(last.size()==2048*6);
            for (unsigned c=0;c<6;++c) {
                double peak=0,error=0;
                for (unsigned i=0;i<2048;++i) {
                    // -6 dB is a binary halving in the direct gain equation.
                    auto y=wave[8192+i-1313]*expected[flags>>1][c]*(flags&1?.5:1.);
                    peak=std::max(peak,std::abs(y));
                    error=std::max(error,std::abs(y-last[6*i+c]));
                }
                CHECK(error<.005*peak+1e-11);
            }
        }
    }
}
