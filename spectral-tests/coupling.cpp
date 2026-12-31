#include "check.hpp"
#include "coupling.hpp"
#include <fstream>
#include <cmath>
using namespace test;
namespace {
Data tables() {
    std::ifstream f(".build/acpl",std::ios::binary);
    CHECK(f);
    return Data(std::istreambuf_iterator<char>(f),{});
}
}
TEST(coupling_parameter_sets) {
    AcplTables plan(tables());
    std::ifstream f(".build/couple-cases",std::ios::binary);
    CHECK(f);
    unsigned cases=0;
    while (f.peek()!=EOF) {
        unsigned band=f.get(),coarse=f.get(),steep=f.get(),two=f.get(),kind=f.get();
        uint16_t size{};
        CHECK(bool(f.read(reinterpret_cast<char*>(&size),2)));
        Data data((size+7)/8);
        CHECK(bool(f.read(reinterpret_cast<char*>(data.data()),data.size())));
        ExtensionConfig cfg;
        cfg.quant0=coarse; cfg.quant1=!coarse;
        cfg.paramBands=band; cfg.couplingStart=kind==1; cfg.codec=kind==2?4:kind==1?2:3;
        auto read=[&](Bytes bytes) {
            AcplState state;
            return state.read(plan,bytes,0,cfg,16);
        };
        auto control=read(data);
        CHECK(control.endBit==size && control.count==two+1 && control.steep==steep);
        CHECK(control.values[0][4][0]==-1 && control.values[0][4][2]==0);
        if (kind==2) {
            CHECK(control.values[0][4][1]==1);
            CHECK(control.values[0][4][5]==3*(coarse?1638.:3276.)/16384);
            CHECK(control.values[0][4][6]==-(coarse?1638.:3276.)/16384);
        }
        if (two) CHECK(std::abs(control.values[1][4][0]-(coarse?-.8625:-.940625))<1e-9);
        for (size_t i=0;i<data.size();++i) rejects([&]{read(Bytes(data).first(i));});
        auto probe=[&](const Data& alt) {
            try {CHECK(read(alt).endBit<=alt.size()*8);} catch (Error) {}
        };
        for (unsigned j=0;j<size;++j) {
            auto alt=data;
            alt[j/8]^=128>>(j%8);
            probe(alt);
        }
        unsigned seed=cases;
        for (unsigned i=0;i<40;++i) {
            auto alt=data;
            for (auto& x:alt) {seed=1664525u*seed+1013904223u;x=seed>>24;}
            probe(alt);
        }
        ++cases;
    }
    CHECK(cases==96);
}
TEST(coupling_table_bounds) {
    auto data=tables();
    for (unsigned j=0;j<data.size();++j) rejects([&]{AcplTables a(Bytes(data).first(j));});
    unsigned seed=5;
    for (unsigned j=0;j<256;++j) {
        Data alt=data;
        if (j%2) alt[j*271%alt.size()]^=1<<((j/2)%8);
        else for (auto& x:alt) {seed=1664525u*seed+1013904223u;x=seed>>24;}
        try {AcplTables a(alt);} catch (Error) {}
    }
}

TEST(pair_and_field_coupling) {
    AcplTables plan(tables());
    AcplSynthesis engine;
    QmfFrame x{},y{};
    AcplControl ctrl{};
    ctrl.count=2;
    for (unsigned j=0;j<15;++j) {
        x[j].fill({1.,-1.});
        y[j].fill({.75,-.5});
    }
    for (unsigned k=0;k<64;++k) {
        ctrl.values[0][k][0]=.875;
        ctrl.values[1][k][0]=-.125;
    }
    engine.pair(plan,ctrl,x,y,15,4,0);
    for (unsigned j=0;j<15;++j) {
        CHECK(x[j][0]==std::complex<double>(1.75,-1.5));
        CHECK(y[j][3]==std::complex<double>(.25,-.5));
        const auto a=j<7?(j+1)/8.:(13.-j)/8.;
        CHECK(x[j][4]==std::complex<double>(1+a,-1-a));
        CHECK(y[j][63]==std::complex<double>(1-a,-1+a));
    }
    ctrl.steep=true;
    ctrl.times[0]=1; ctrl.times[1]=3;
    for (unsigned j=0;j<15;++j) x[j].fill({2.,0.});
    engine.pair(plan,ctrl,x,y,15,0,0);
    CHECK(x[0][0].real()==1.75 && x[1][0].real()==3.75 && x[3][0].real()==1.75);
    AcplSynthesis field;
    std::vector<QmfFrame> in(5);
    in[0][0][0]=1;
    in[1][0][0]=-2;
    ctrl.count=1;
    ctrl.times[0]=0;
    for (auto& v:ctrl.values[0])
        v={1.,-1.,0.,0.,0.,.5,.25,.25,-.5,.75,.25};
    field.field(plan,ctrl,in,16);
    CHECK(in[0][0][0]==0. && in[1][0][0]==0. && in[3][0][0]==0.);
    CHECK(std::abs(in[2][0][0]-.25*(2+std::sqrt(2.)))<1e-12);
    CHECK(std::abs(in[4][0][0]-1.25*(2+std::sqrt(2.)))<1e-12);
}

TEST(decorrelation_ducking) {
    AcplTables plan(tables());
    Decorrelator d;
    QmfSlot in{},out{};
    double weight=0;
    for (unsigned t=0;t<=7;++t) {
        in[1]=double(t==0);
        out=d.process(plan,in,0);
        if (t<7) CHECK(out[1]==0.);
        if (t) weight+=.25*std::pow(.75,7-t)*std::pow(.76592833836465,t);
    }
    const double target=.1688*.25*std::pow(.75,7)/(1.5*(weight+1e-9));
    CHECK(std::abs(out[1]-target)<1e-12);
}

// I table 189 and pseudocode 109. With beta zero and a unit mid
// signal, 1 - surround (before the final gain) recovers alpha.
TEST(coupling_at_25_and_2997) {
    AcplTables plan(tables());
    for (unsigned slots:{32u,24u}) {
        AcplSynthesis engine;
        AcplControl ctrl{};
        QmfFrame mid{},surround{};
        auto check=[&](auto expected) {
            for (unsigned t=0;t<slots;++t) mid[t][0]=1.;
            engine.pair(plan,ctrl,mid,surround,slots,0,0);
            for (unsigned t=0;t<slots;++t)
                CHECK(std::abs(surround[t][0]-(1.-expected(t)))<1e-14);
        };
        ctrl.count=1;
        ctrl.values[0][0][0]=.75;
        check([&](unsigned t) {return .75*(t+1)/slots;});
        ctrl.count=2;
        ctrl.values[0][0][0]=-.25;
        ctrl.values[1][0][0]=.25;
        check([&](unsigned t) {
            const unsigned half=slots/2;
            return t<half?.75-double(t+1)/half:-.25+.5*(t+1-half)/half;
        });
        ctrl.count=1;
        ctrl.steep=true;
        ctrl.times[0]=slots-1;
        check([&](unsigned t) {return t==slots-1?-.25:.25;});
    }
}
