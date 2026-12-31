#include "check.hpp"
#include "dynamics.hpp"
#include <fstream>
#include <cmath>
using namespace test;
using detail::Bits;
namespace {
Data loadToolData() {
    std::ifstream book(".build/metadata",std::ios::binary);
    return Data(std::istreambuf_iterator<char>(book),{});
}
void delta(Writer& w,int v) {
    auto pack=loadToolData();
    Bits b(pack);
    CHECK(b.get(16)==255);
    b.skip(40*(127+v));
    auto n=b.get(8);
    w.put(n,b.get(32));
}
void gains(Writer& w,unsigned cfg) {
    w.put(4,8); w.put(3,1); w.put(3,0); w.put(2,cfg);w.put(3,0);
    Writer g;g.put(2,0);g.put(7,58);
    if (cfg) {
        for (unsigned c=0;c<3;++c) for (unsigned k=0;k<(1u<<(cfg-1));++k)
            for (unsigned sf=0;sf<2;++sf) if (c||k||sf) delta(g,sf?1:k?2:3);
    }
    w.put(6,g.count%64); w.put(1,g.count>=64);
    if (g.count>=64) w.variable(2,g.count/64);
    Bits bit(g.data);
    for (unsigned i=0;i<g.count;++i) w.put(1,bit.get(1));
}
}
TEST(drc_direct) {
    ToolTables tables(loadToolData());
    for (unsigned cfg=0;cfg<4;++cfg) {
        Writer w;
        gains(w,cfg);
        auto read=[&](Bytes data) {
            Bits bits(data);
            DrcReader reader;
            auto frame=reader.read(bits,tables,4,8,true,-24,false);
            return std::pair{frame,bits.position()};
        };
        auto [frame,size]=read(w.data);
        CHECK(size==w.count && frame.active && !frame.curve);
        std::vector<QmfFrame> q(6);
        for (auto& c:q) for (auto& t:c) t.fill(1.);
        DrcSynthesis bank;
        bank.apply(frame,q,4,false,8,48000,1.,{});
        for (unsigned c=0;c<6;++c) for (unsigned t=0;t<8;++t) for (unsigned k=0;k<64;++k) {
            const unsigned group=c<2||c==5?0:c==2?1:2;
            const unsigned band=cfg<=1?0:cfg==2?(k>=5):k==0?0:k<5?1:k<=16?2:3;
            double db=-6.+(cfg?group*3+band*2+t/4:0);
            CHECK(std::abs(q[c][t][k]-std::pow(2.,db/6))<1e-12);
        }
        for (unsigned n=0;n<w.data.size();++n) rejects([&]{read(Bytes(w.data).first(n));});
        auto probe=[&](Data x) {
            try {CHECK(read(x).second<=x.size()*8);} catch (Error) {}
        };
        for (unsigned i=0;i<w.count;++i) {
            auto x=w.data;x[i/8]^=128>>(i%8);probe(x);
        }
        unsigned seed=cfg;
        for (unsigned i=0;i<1000;++i) {
            Data x(i%100);
            for (auto& b:x) b=(seed=seed*1664525u+1013904223u)>>24;
            probe(x);
        }
    }
}
TEST(drc_curves) {
    ToolTables tables(loadToolData());
    DrcReader reader;
    for (unsigned profile=0;profile<7;++profile) {
        Writer w;w.put(4,8);w.put(3,1);w.put(1,0);w.put(1,profile<6);
        if (profile==6) {
            w.put(1,1);
            w.put(4,2);w.put(4,3);
            w.put(4,6);w.put(5,3);w.put(1,1);w.put(4,2);w.put(5,5);
            w.put(5,12);w.put(6,5);w.put(1,1);w.put(5,4);w.put(5,4);
            w.put(1,1);
        }
        w.put(3,profile<6?profile:0);w.put(3,4);
        Bits bits(w.data);
        auto d=reader.read(bits,tables,1,32,true,-24,false);
        CHECK(d.active && d.curve && d.reset && bits.position()==w.count);
        auto& curve=*d.curve;
        CHECK(curve.db(0)==0);
        if (profile==6) {
            CHECK(curve.db(-10)==4.5 && curve.db(11)==-8.5);
            CHECK(curve.db(100)==-12 && curve.db(-100)==6);
        }
        if (profile==3) {
            CHECK(curve.db(-12)==6 && curve.db(15)==-5);
            std::vector<QmfFrame> q(2);
            for (auto& c:q) for(auto& slot:c) slot.fill(1.);
            std::array<double,32> levels{};
            levels[0]=-12;
            DrcSynthesis synth;
            synth.apply(d,q,1,false,32,48000,1.,levels);
            double start=std::pow(10.,.3);
            CHECK(std::abs(q[1][0][63]-start)<1e-12);
            CHECK(std::abs(q[0][1][0]-(1.+(start-1)*std::pow(.5,1./75)))<1e-12);
        }
    }
}
