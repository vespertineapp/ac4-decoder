#include "check.hpp"
#include "asf.hpp"
#include <fstream>
#include <cmath>

using namespace test;
TEST(channel_elements) {
    std::ifstream pack(".build/books",std::ios::binary);
    Data tables(std::istreambuf_iterator<char>(pack),{});
    MusicAsf decoder(tables);
    std::ifstream f(".build/channel-cases",std::ios::binary);
    CHECK(bool(f));
    unsigned cases=0;
    bool damaged[16]{};
    while (f.peek()!=EOF) {
        const unsigned mode=f.get(),count=f.get();
        uint16_t size{};
        CHECK(mode>=2 && mode<=15 && count<=24);
        CHECK(bool(f.read(reinterpret_cast<char*>(&size),2)));
        Data data((size+7)/8);
        CHECK(bool(f.read(reinterpret_cast<char*>(data.data()),data.size())));
        auto result=decoder.element(data,mode,0,2048);
        CHECK(count==result.channels && count==result.lines.size());
        for (unsigned i=0;i<count;++i) {
            double x=0;
            CHECK(bool(f.read(reinterpret_cast<char*>(&x),8)));
            if (result.lines[i][0]!=x)
                std::printf("case %u mode %u channel %u expected %g got %g\n",
                            cases,mode,i,x,result.lines[i][0]);
            CHECK(result.lines[i][0]==x);
            CHECK(result.windows[i]==std::vector<unsigned>{2048});
            for (unsigned j=1;j<2048;++j) CHECK(result.lines[i][j]==0);
        }
        if (!damaged[mode]) {
            damaged[mode]=true;
            auto probe=[&](Bytes input) {
                try {
                    auto out=decoder.element(input,mode,0,2048);
                    for (const auto& lines:out.lines) CHECK(std::isfinite(lines[0]));
                } catch (Error) {}
            };
            for (unsigned j=0;j<data.size();++j)
                rejects([&]{decoder.element(Bytes(data).first(j),mode,0,2048);});
            for (unsigned j=0;j<size;++j) {
                Data alt=data;
                alt[j/8]^=1<<(j%8);
                probe(alt);
            }
            unsigned state=mode;
            for (unsigned j=0;j<128;++j) {
                Data alt(j+1);
                for (auto& x:alt) { state=1664525u*state+1013904223u; x=state>>24; }
                alt[0]&=31;
                probe(alt);
            }
        }
        ++cases;
    }
    std::printf("Channel configurations tested %u\n",cases);
    CHECK(cases>=500);
}

#include "music.hpp"
TEST(immersive_and_dual_lfe_pcm) {
    std::ifstream pack(".build/books",std::ios::binary);
    Data tables(std::istreambuf_iterator<char>(pack),{});
    std::ifstream f(".build/coupling-cases",std::ios::binary);
    for (unsigned mode=11;mode<=15;++mode) {
        ElementDecoder decoder(tables);
        unsigned count=f.get();
        uint16_t bits{};
        CHECK(count<=24 && bool(f.read(reinterpret_cast<char*>(&bits),2)));
        Data bytes((bits+7)/8);
        CHECK(bool(f.read(reinterpret_cast<char*>(bytes.data()),bytes.size())));
        auto pcm=decoder.process(bytes,mode,0,2048,48000,true);
        CHECK(pcm.size()==count*2048 && decoder.channelCount()==count);
        double peak=0;
        for (float x:pcm) {
            float y{};
            CHECK(bool(f.read(reinterpret_cast<char*>(&y),sizeof(y))));
            CHECK(std::isfinite(x) && std::abs(x-y)<1e-6);
            peak=std::max(peak,double(std::abs(x-y)));
        }
        std::printf("mode %u, %u channels, maximum rounded error %.10g\n",mode,count,peak);
    }
}

TEST(lfe_full_length_at_high_rate) {
    std::ifstream pack(".build/books",std::ios::binary);
    Data tables(std::istreambuf_iterator<char>(pack),{});
    for (unsigned n:{384,512}) {
        MusicAsf decoder(tables);
        Writer w;
        w.put(3,0); // SIMPLE 5.1
        w.put(2,0); w.put(8,100); w.put(1,0); // implicit full LFE, no bands or fill
        w.put(2,3); // five joined tracks
        w.put(2,1); w.put(5,0); w.put(1,1); // two short blocks in one group
        w.put(4,0); w.put(10,0);
        for (unsigned j=0;j<5;++j) { w.put(8,100); w.put(1,0); }
        auto out=decoder.element(w.data,4,0,n,4,Data{0});
        CHECK(out.windows[5]==std::vector<unsigned>{4*n});
        for (unsigned i=0;i<5;++i)
            CHECK(out.windows[i]==std::vector<unsigned>({2*n,2*n}));
    }
}
