#include "check.hpp"
#include "payload.hpp"
#include "movie_fixture.hpp"
#include <array>
using namespace test;

TEST(audio_size_extensions) {
    for (unsigned size : {1,32767,32768,4194304}) {
        Writer w;
        w.put(15,size & 32767); w.put(1,size >= 32768);
        if (size >= 32768) w.variable(7,size>>15);
        auto header = w.data.size();
        w.data.resize(header+size+7,0xa7);
        auto p = split(w.data);
        CHECK(p.audio.offset==header && p.audio.size==size);
        CHECK(p.metadata.offset==header+size && p.metadata.size==7);
        rejects([&]{split(Bytes(w.data).first(header+size-1));},Error::truncated);
    }
    rejects([]{split(Data{0xff,0xff,0xff,0xff,0xff});},Error::limit);
}

static Data fragment(unsigned rate, unsigned fraction, unsigned seq, unsigned size) {
    Writer w;
    bool start = seq%fraction==0;
    w.prefix(2,rate,seq,1,0,true,-1,start); w.put(1,0);
    w.put(1,1); w.put(2,2); w.put(3,2); w.put(1,0);
    if (rate>=7 && rate<=9) w.put(1,0);
    if (rate!=13) {
        w.put(1,1);
        if (rate>=10) w.put(1,fraction==4);
    }
    w.put(10,0); w.put(1,0); w.put(3,0); w.put(2,0);
    w.put(1,0); w.put(1,start); w.put(2,0);
    w.put(4,0b1011); w.put(2,2); w.put(2,0); w.put(1,start); w.put(2,1); w.put(1,0);
    auto data=w.finish({start?2u:0u,size,3});
    for (unsigned i=0;i<size;++i) data[data.size()-4-i]=uint8_t(seq);
    return data;
}
TEST(fractional_units) {
    for (unsigned rate=5;rate<=13;++rate) {
        for (unsigned fraction : {1,2,4}) {
            if ((rate==13)!=(fraction==1) || (rate<10 && fraction==4)) continue;
            std::vector<Data> data;
            std::vector<Bytes> frames;
            Data expected;
            for (unsigned i=0;i<fraction;++i) {
                const unsigned size=i==1 ? 0 : i+2;
                data.push_back(fragment(rate,fraction,i+4,size));
                expected.insert(expected.end(),size,uint8_t(i+4));
            }
            for (auto& d : data) frames.emplace_back(d);
            auto unit=assemble(frames,0);
            CHECK(unit.parts.size()==2 && unit.parts.at(0).index==0 && unit.parts.at(0).data.size()==2);
            CHECK(unit.parts.at(1).index==1 && unit.parts.at(1).data==expected);
            CHECK(unit.audioRateIndex==(rate==13 ? 13 : rate-(rate<10?5:fraction==2?3:8)));
            frames.pop_back();
            rejects([&]{assemble(frames,0);});
        }
    }
}
TEST(fragment_damage) {
    Data a=fragment(10,2,8,3), b=fragment(10,2,9,4);
    std::array<Bytes,2> frames{a,b};
    CHECK(assemble(frames,0).parts.at(1).data.size()==7);
    rejects([&]{assemble(frames,1);});
    for (auto bad : {fragment(10,2,11,3),fragment(10,2,8,3),fragment(12,2,9,3),fragment(10,4,9,3)}) {
        frames[1]=bad;
        rejects([&]{assemble(frames,0);});
    }
    frames={b,a};
    rejects([&]{assemble(frames,0);});
}
TEST(random_and_mutated_input) {
    unsigned seed=0xc4f001u;
    auto draw=[&](){ seed=1664525u*seed+1013904223u; return seed>>24; };
    const auto mp4=fixture();
    const auto raw=fragment(13,1,0,5);
    CHECK(assemble(std::array<Bytes,1>{raw},0).parts.size()==2);
    for (int i=0;i<4096;++i) {
        Data bytes(draw());
        for (auto& v:bytes) v=uint8_t(draw());
        if (i%3==1) bytes=mp4;
        if (i%3==2) bytes=raw;
        if (!bytes.empty()) bytes[(draw()*256+draw())%bytes.size()] ^= 1u<<(draw()%8);
        try {
            auto f=parse(bytes);
            size_t end=f.tocBytes+f.leadingFill;
            for (auto s:f.streams) {
                CHECK(s.offset==end);
                end+=s.size;
                CHECK(end<=bytes.size());
            }
            CHECK(end+f.trailingFill==bytes.size());
        } catch (Error) {}
        try { CHECK(ac4::sync(bytes).total<=bytes.size()); } catch (Error) {}
        try { (void)dac4(bytes); } catch (Error) {}
        try { (void)assemble(std::array<Bytes,1>{bytes},0); } catch (Error) {}
        try { CHECK(split(bytes).metadata.offset<=bytes.size()); } catch (Error) {}
        try {
            for (auto s : movie(bytes).samples) CHECK(s.offset+s.size<=bytes.size());
        } catch (Error) {}
    }
}
