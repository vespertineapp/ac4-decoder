#include "check.hpp"
#include "ajoc.hpp"
#include <fstream>
#include <cmath>
using namespace test;
namespace {
Data load(const char* name) {
    std::ifstream f(name,std::ios::binary);
    return Data(std::istreambuf_iterator<char>(f),{});
}
}
TEST(ajoc_matrices) {
    AjocTables tables(load(".build/ajoc"));
    AcplTables filters(load(".build/acpl"));
    std::ifstream f(".build/ajoc-cases",std::ios::binary);
    CHECK(f);
    unsigned cases=0;
    while (f.peek()!=EOF) {
        unsigned code=f.get(),coarse=f.get(),sparse=f.get(),wet=f.get();
        uint16_t size;
        CHECK(f.read(reinterpret_cast<char*>(&size),2));
        Data data((size+7)/8);
        CHECK(f.read(reinterpret_cast<char*>(data.data()),data.size()));
        auto decode=[&](Bytes in) {
            detail::Bits b(in);
            AjocReader reader;
            auto result=reader.read(b,tables,2,2,8,true);
            CHECK(b.position()<=in.size()*8);
            return result;
        };
        auto packet=decode(data);
        CHECK(packet.endBit==size && packet.maximum==6 && packet.dialogue.size()==1);
        CHECK(packet.dialogue[0].downmix[0]==1 && packet.dialogue[0].downmix[1]==0);
        double unit=(coarse?.2001953125:.10009765625);
        for (unsigned k=0;k<64;++k) {
            CHECK(packet.points[0].matrix[0][k]==5*unit);
            CHECK(packet.points[0].matrix[1][k]==(sparse?0:-2)*unit);
            CHECK(packet.points[1].matrix[0][k]==0.);
            if (wet) CHECK(packet.points[0].matrix[2][k]==2*unit);
        }
        AjocSynthesis bank;
        std::vector<QmfFrame> x(2);
        for (auto& t:x[0]) t.fill(2.);
        for (auto& t:x[1]) t.fill(3.);
        for (unsigned i=0;i<2;++i) {
            if (i) packet.points.clear();
            auto result=bank.apply(packet,filters,x,8,6.);
            CHECK(result.size()==2);
            for (unsigned j=0;j<8;++j) for (unsigned k=0;k<64;++k) {
                CHECK(result[1][j][k]==0. && std::isfinite(std::abs(result[0][j][k])));
                if (wet) continue;
                unsigned t=i*8+j;
                double factor=t<4?t/4.:t<6?1.:(16.-t)/10;
                double dry=(sparse?10:4)*unit*std::pow(10.,.3);
                CHECK(std::abs(result[0][j][k]-dry*factor)<1e-10);
            }
        }
        for (unsigned n=0;n<data.size();++n) rejects([&]{decode(Bytes(data).first(n));});
        auto probe=[&](Data x){try {decode(x);}catch(Error){}};
        for (unsigned i=0;i<size;++i) {
            auto x=data;x[i/8]^=128>>(i%8);probe(x);
        }
        unsigned seed=code+cases++;
        for (unsigned j=0;j<100;++j) {
            Data x(j);
            for (auto& b:x) b=(seed=seed*1664525u+1013904223u)>>24;
            probe(x);
        }
    }
    CHECK(cases==64);
}
TEST(ajoc_varying_decorrelator_count) {
    AjocTables tables(load(".build/ajoc"));
    AcplTables filters(load(".build/acpl"));
    std::ifstream f(".build/ajoc-changing",std::ios::binary);
    CHECK(f);
    AjocReader reader;
    AjocSynthesis bank;
    std::vector<QmfFrame> x(2);
    for (auto& row:x[0]) row.fill(3.);
    for (auto& row:x[1]) row.fill(5.);
    unsigned slot=0;
    for (unsigned d:{0,2,7,4,1,6,0,5,3}) {
        int size=f.get();
        CHECK(size>0);
        Data data(size);
        CHECK(f.read(reinterpret_cast<char*>(data.data()),size));
        detail::Bits b(data);
        auto control=reader.read(b,tables,2,2,6,slot==0);
        CHECK(control.decorrelators==d);
        auto y=bank.apply(control,filters,x,6);
        for (unsigned t=0;t<6;++t) {
            double value=.10009765625*std::min(1.,(slot++)/32.);
            for (unsigned k=0;k<64;++k) {
                CHECK(std::abs(y[0][t][k]-value*3)<1e-12);
                CHECK(std::abs(y[1][t][k]-value*10)<1e-12);
            }
        }
    }
    AjocPacket incompatible;
    incompatible.inputs=2;
    incompatible.outputs=3;
    rejects([&]{bank.apply(incompatible,filters,x,6);},Error::unsupported);
}

TEST(ajoc_ramp_endpoints_and_retarget) {
    // A point is a knot of the piecewise linear curve. Start at slot
    // two, interrupt a 4-slot ramp at slot four and reach zero at six.
    AcplTables tables(load(".build/acpl"));
    AjocPacket p;
    p.inputs=p.outputs=1;
    p.maximum=12;
    p.dialogue.push_back({0,{1.}});
    AjocPoint a{2,4,{AjocBand{}}};
    a.matrix[0].fill(1.);
    p.points.push_back(a);
    AjocSynthesis full,core;
    std::vector<QmfFrame> x(1);
    for (auto& row:x.front()) row.fill(1.);
    constexpr double answer[]={0,0,0,.25,.5,.25,0,0};
    for (unsigned block=0;block<2;++block) {
        if (block) p.points={AjocPoint{0,2,{AjocBand{}}}};
        auto y=full.apply(p,tables,x,4);
        auto z=core.core(p,x,4,20*std::log10(2.));
        for (unsigned t=0;t<4;++t) {
            const auto u=answer[4*block+t];
            const auto mix=block?1.:(t+1)/4.;
            CHECK(std::abs(y[0][t][0]-u)<1e-12);
            CHECK(std::abs(z[0][t][0]-(1.+mix*u))<1e-12);
        }
    }
}
