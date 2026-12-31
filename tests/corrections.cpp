#include "check.hpp"
#include "metadata.hpp"
#include "bits.hpp"
#include <random>
#include <cmath>
using namespace test;
namespace {
Writer corrections(int mode,int core,bool present,int code) {
    Writer w;
    w.put(1,1);w.put(4,0);w.put(3,0);w.put(8,mode<0?192:128);
    w.put(7,96);w.put(7,0);
    if (mode<0) {
        w.put(2,2);w.put(6,0);w.put(6,63);
    }
    w.put(1,0);
    if (mode>=11) w.put(1,0);
    if (mode>=3 || core>=3) w.put(1,0);
    if (mode<0) w.put(1,1);
    w.put(1,1);
    unsigned j=0;
    auto item=[&] {
        w.put(1,present);
        if (present) w.put(5,(j++ +code)%32);
    };
    item();item();
    item();item();item();
    if (mode<0 || mode>=11) {item();item();item();}
    if (core>=5) item();
    if (core>=3) {
        item();item();
        if (present) w.put(5,(j++ +code)%32);
    }
    if (mode<0) item();
    return w;
}
}
TEST(channel_and_object_level_blocks) {
    for (int mode:{-1,6,12,13}) for (int core:{-1,3,4,5,6}) {
        if (mode>=0 && core!=(mode==6?-1:mode==12?6:5)) continue;
        for (unsigned code=0;code<32;++code) {
            auto parse=[&](Bytes data,MixInfo prior={}) {
                detail::Bits reader(data);
                return mode<0?objectPresentationMetadata(reader,2,core,prior):
                              presentationMetadata(data,unsigned(mode),prior);
            };
            auto w=corrections(mode,core,true,code);
            auto m=parse(w.data);
            CHECK(m.end==w.count && m.immersive && m.commonTiming==(mode<0));
            CHECK(m.level.dialnorm==-24 && m.groupGains && m.groupGains->back()==(mode<0?0:1));
            auto expected=[&](unsigned n) {
                auto v=(code+n)%32;
                return v==31?0.:(15.-v)/2;
            };
            CHECK(m.mix.leftRight.correction==expected(0));
            CHECK(m.mix.matrix.correction==expected(1));
            CHECK(m.mix.layoutCorrections[0]==expected(2));
            CHECK(m.mix.layoutCorrections[1]==expected(3));
            CHECK(m.mix.layoutCorrections[3]==expected(4));
            if (mode!=6) {
                CHECK(m.mix.layoutCorrections[5]==expected(5));
                CHECK(m.mix.layoutCorrections[4]==expected(6));
                CHECK(m.mix.layoutCorrections[2]==expected(7));
            }
            unsigned at=8;
            if (core>=5) CHECK(m.mix.coreFiveTwo==expected(at++));
            if (core>=3) {
                CHECK(m.mix.coreFive==expected(at++));
                CHECK(m.mix.coreLR==expected(at++));
                CHECK(m.mix.coreMatrix==expected(at++));
            }
            if (mode<0) CHECK(m.mix.layoutCorrections[8]==expected(at));
            auto next=parse(corrections(mode,core,false,0).data,m.mix);
            CHECK(next.mix.layoutCorrections==m.mix.layoutCorrections);
            if (mode==12) {
                std::vector<float> input(12);
                input.front()=.75f;
                for (unsigned id=0;id<6;++id) {
                    auto pcm=customMix(input,12,m.mix,ChannelTarget(id));
                    CHECK(std::abs(pcm[0]-.75*std::pow(2.,m.mix.layoutCorrections[id]/6.))<1e-6);
                }
            }
            for (unsigned k=0;k<w.data.size();++k)
                rejects([&]{parse(Bytes(w.data).first(k));});
            for (unsigned k=0;k<w.count;++k) {
                auto bad=w.data;
                bad[k/8]^=128>>(k%8);
                try {CHECK(parse(bad).end<=8*bad.size());} catch (Error) {}
            }
        }
    }
    std::mt19937 rng(209);
    for (unsigned j=0;j<3000;++j) {
        Data raw(rng()%128);
        for (auto& b:raw) b=rng();
        try {
            detail::Bits reader(raw);
            auto m=objectPresentationMetadata(reader,j%5+1,j%2?4:-1);
            CHECK(m.end==reader.position());
        } catch (Error) {}
    }
}
