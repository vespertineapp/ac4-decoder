#include "check.hpp"
#include "aspx.hpp"
#include <fstream>
#include <cmath>

using namespace test;
namespace {
Data load() {
    std::ifstream f(".build/aspx",std::ios::binary);
    CHECK(f);
    return Data(std::istreambuf_iterator<char>(f),{});
}
}
TEST(aspx_read_and_dequantize) {
    auto tables=load();
    AspxTables plan(tables);
    std::ifstream f(".build/aspx-cases",std::ios::binary);
    CHECK(f);
    unsigned total=0;
    while (f.peek()!=EOF) {
        const unsigned cls=f.get(),res=f.get(),style=f.get(),coarse=f.get(),mask=f.get(),env=f.get();
        uint16_t n{},bits{};
        CHECK(bool(f.read(reinterpret_cast<char*>(&n),2)));
        CHECK(bool(f.read(reinterpret_cast<char*>(&bits),2)));
        Data border(env+1),high(env),data((bits+7)/8);
        for (auto* d:{&border,&high,&data})
            CHECK(bool(f.read(reinterpret_cast<char*>(d->data()),d->size())));
        ExtensionConfig config;
        config.codec=1;
        config.start=5; config.stop=2; config.noiseGroups=3;
        config.quantize=coarse; config.moreEnvelopes=true; config.resolution=res;
        const unsigned count=style?2:1;
        auto read=[&](Bytes x) {
            AspxState state;
            return state.read(plan,x,0,config,n,count,true);
        };
        auto frame=read(data);
        CHECK(frame.endBit==bits && frame.balance==(style==2));
        CHECK(frame.grid.high.size()==6 && frame.grid.low.size()==4 && frame.grid.noise.size()==3);
        CHECK(frame.grid.high.front()==22 && frame.grid.high.back()==32);
        for (unsigned c=0;c<count;++c) {
            const auto& ch=frame.ch[c];
            CHECK(ch.type==cls && ch.signal.size()==env && ch.noise.size()==2);
            CHECK(ch.tna[0]==1 && ch.tna[1]==2);
            CHECK(ch.harmonic[4]==bool(mask) && ch.harmonic[0]==bool(mask));
            CHECK(ch.frequency[3]==bool(mask && !c));
            CHECK(ch.time[1]==bool(mask));
            for (unsigned i=0;i<env;++i) {
                const auto& x=ch.signal[i];
                CHECK(x.first==border[i] && x.last==border[i+1] && x.high==high[i]);
                for (unsigned k=22;k<32;++k) {
                    const double expected=4096*std::pow(coarse?2.:std::sqrt(2.),i);
                    CHECK(std::abs(expected-x.value[k])<1e-8);
                }
            }
            for (unsigned k=22;k<32;++k)
                CHECK(ch.noise[0].value[k]==4 && ch.noise[1].value[k]==8);
        }
        for (unsigned i=0;i<data.size();++i) rejects([&]{read(Bytes(data).first(i));});
        if (total%7==0) {
            auto probe=[&](const Data& alt) {
                try {CHECK(read(alt).endBit<=alt.size()*8);} catch (Error) {}
            };
            for (unsigned j=0;j<bits;++j) {
                Data alt=data;
                alt[j/8]^=128>>(j%8);
                probe(alt);
            }
            unsigned seed=total;
            for (unsigned i=0;i<20;++i) {
                Data alt(data.size());
                for (auto& b:alt) {seed=1664525u*seed+1013904223u; b=seed>>24;}
                probe(alt);
            }
        }
        ++total;
    }
    std::printf("A-SPX framing, masks and dequantization %u packets\n",total);
    CHECK(total>700);
}
TEST(aspx_table_damage) {
    auto bytes=load();
    for (unsigned i=0;i<bytes.size();++i) rejects([&]{AspxTables p(Bytes(bytes).first(i));});
    unsigned seed=1;
    for (unsigned i=0;i<256;++i) {
        Data alt=bytes;
        if (i%2) alt[(i*199)%alt.size()]^=128>>((i/2)%8);
        else for (auto& b:alt) {seed=1664525u*seed+1013904223u; b=seed>>24;}
        try {AspxTables p(alt);} catch (Error) {}
    }
}

TEST(aspx_dependence_and_end_bit) {
    AspxTables plan(load());
    std::ifstream f(".build/aspx-follow",std::ios::binary);
    ExtensionConfig cfg;
    cfg.codec=1; cfg.start=5; cfg.stop=2; cfg.noiseGroups=3;
    cfg.quantize=true; cfg.moreEnvelopes=true;
    AspxState state;
    for (unsigned i=0;i<3;++i) {
        uint16_t bits{};
        CHECK(bool(f.read(reinterpret_cast<char*>(&bits),2)));
        Data payload((bits+7)/8);
        CHECK(bool(f.read(reinterpret_cast<char*>(payload.data()),payload.size())));
        auto out=state.read(plan,payload,5,cfg,384,1,i!=2);
        CHECK(out.endBit==bits);
        const auto& ch=out.ch[0];
        if (!i) CHECK(ch.signal[0].last==2 && ch.signal[2].last==4 && ch.signal[3].last==6);
        const auto& e=ch.signal.back();
        CHECK(e.value[24]==(i==0?65536:i==1?2048:1024));
        CHECK(ch.noise[0].value[22]==(i==2?.25:.5));
    }
}
TEST(aspx_track_groups) {
    CHECK(aspxGroups(4,3)==std::vector<TrackPair>({{0,1},{2,2}}));
    CHECK(aspxGroups(8,1)==std::vector<TrackPair>({{0,1},{5,6},{2,2},{3,4}}));
    CHECK(aspxGroups(14,1)==std::vector<TrackPair>({{3,7},{4,8},{2,2},{11,0},{12,1},{5,9},{6,10}}));
    CHECK(aspxGroups(15,1).size()==11);
}
TEST(aspx_touching_intervals) {
    AspxTables tables(load());
    ExtensionConfig cfg;
    cfg.codec=1;cfg.start=5;cfg.stop=2;cfg.noiseGroups=3;
    cfg.moreEnvelopes=true;cfg.resolution=3;
    std::ifstream f(".build/aspx-transition",std::ios::binary);
    Data payload[3];
    for (auto& x:payload) {
        uint16_t bits{};
        CHECK(f.read(reinterpret_cast<char*>(&bits),2));
        x.resize((bits+7)/8);
        CHECK(f.read(reinterpret_cast<char*>(x.data()),x.size()));
    }
    for (unsigned over=0;over<2;++over) {
        AspxState state;
        auto a=state.read(tables,payload[over],0,cfg,2048,1,true);
        CHECK(a.ch[0].signal.back().last==16+over);
        auto next=[&]{return state.read(tables,payload[2],0,cfg,2048,1,false);};
        if (over) rejects(next);
        else {
            auto b=next();
            CHECK(b.ch[0].signal[0].first==0 && b.ch[0].signal[1].last==16);
        }
    }
}
