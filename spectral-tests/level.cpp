#include "check.hpp"
#include "playback.hpp"
#include <cmath>
#include <fstream>
using namespace test;
namespace {
Data levelPacket(unsigned code,int threshold=0,unsigned gain=0,int ratio=-1) {
    Writer w;
    bool present=ratio!=-1;
    w.put(1,present);
    if (present) {
        w.put(4,ratio<0?1:3);
        w.put(3,0);
        w.put(2,3);
        w.put(1,ratio>=0);
        if (ratio>=0) {
            w.put(6,63);
            w.put(6,41);
            w.put(4,unsigned(ratio));
        }
        w.put(6,unsigned(threshold)&63);
        w.put(5,gain);
        w.put(2,0);
    }
    w.put(7,96);
    w.put(1,1);
    w.put(16,0);
    w.put(1,1);
    w.put(8,code);
    w.put(1,0);
    w.put(5,1);
    w.put(3,0);
    return w.data;
}
Playback levelPlayer(bool correction) {
    std::ifstream f(".build/metadata",std::ios::binary);
    CHECK(f);
    Data t(std::istreambuf_iterator<char>(f),{});
    PlaybackOptions opt;
    opt.realTime=correction;
    return Playback(t,opt);
}
void nextLevel(Playback& player,const Data& data,bool independent) {
    Group group;
    auto& a=group.audio.emplace_back();
    a.version=1;
    a.channelMode=1;
    Presentation p;
    p.groups.push_back(0);
    p.independent=independent;
    player.submit(Data{0,32},data,p,group,32,independent,true);
}
}
TEST(real_time_decibels) {
    for (bool active:{false,true}) {
        auto proc=levelPlayer(active);
        for (unsigned code=0;code<256;++code) {
            nextLevel(proc,levelPacket(code),true);
            std::vector<QmfFrame> signal(2);
            signal[1][21][4]={3,4};
            proc.apply(signal,32,0,48000,1,false);
            const double out=std::abs(signal[1][21][4]);
            const double db=active?(int(code)-128)*.25:0;
            CHECK(std::abs(20*std::log10(out/5)-db)<1e-10);
        }
    }
}

TEST(advanced_compressor_metadata) {
    auto player=levelPlayer(false);
    for (unsigned j=0;j<64;++j) {
        int offset=int(j)-32;
        auto data=levelPacket(152,offset,j%32,j%16);
        nextLevel(player,data,true);
        const auto& info=player.current();
        CHECK(info.advancedDE && info.advancedDE->config);
        CHECK(info.advancedDE->config->attackMs==315 && info.advancedDE->config->releaseMs==820);
        CHECK(info.advancedDE->config->ratio==(1+j%16)/16.);
        CHECK(info.advancedDE->threshold==offset-30 && info.advancedDE->gain==j%32);
        std::vector<QmfFrame> q(2);
        player.apply(q,32,0,48000,1,false);
        nextLevel(player,levelPacket(128,-8,20,-2),false);
        CHECK(info.advancedDE && info.advancedDE->config && info.advancedDE->threshold==-32);
        CHECK(info.advancedDE->config->ratio==(1+j%16)/16.);
        player.apply(q,32,0,48000,1,false);
        nextLevel(player,levelPacket(128),false);
        CHECK(info.advancedDE && info.advancedDE->config && info.advancedDE->gain==20);
        player.apply(q,32,0,48000,1,false);
        nextLevel(player,levelPacket(128),true);
        CHECK(!info.advancedDE);
        player.apply(q,32,0,48000,1,false);
        nextLevel(player,levelPacket(128,0,0,-2),true);
        CHECK(info.advancedDE && !info.advancedDE->config);
        player.apply(q,32,0,48000,1,false);
    }
    auto original=levelPacket(153,-28,16,1);
    auto parse=[](Bytes raw){return presentationMetadata(raw,1);};
    for (unsigned i=0;i<original.size();++i) rejects([&]{parse(Bytes(original).first(i));});
    auto probe=[&](Bytes raw) {
        try {auto m=parse(raw);CHECK(m.end<=8*raw.size());}
        catch (Error) {}
    };
    for (unsigned i=0;i<8*original.size();++i) {
        auto bad=original;
        bad[i/8]^=128>>(i%8);
        probe(bad);
    }
    unsigned seed=21;
    for (unsigned j=0;j<2500;++j) {
        Data raw(j%128);
        for (auto& b:raw) b=(seed=seed*1664525+1013904223)>>24;
        probe(raw);
    }
}
