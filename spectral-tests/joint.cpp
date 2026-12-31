#include "check.hpp"
#include "joint.hpp"
#include <fstream>
#include <cmath>
using namespace test;
TEST(joint_channel_matrix) {
    std::ifstream pack(".build/acpl",std::ios::binary);
    Data tables(std::istreambuf_iterator<char>(pack),{});
    AcplTables plan(tables);
    std::ifstream f(".build/joint-cases",std::ios::binary);
    CHECK(f);
    unsigned cases=0;
    while (f.peek()!=EOF) {
        unsigned kind=f.get(),steep=f.get(),two=f.get();
        uint16_t size{};
        CHECK(bool(f.read(reinterpret_cast<char*>(&size),2)));
        Data data((size+7)/8);
        CHECK(bool(f.read(reinterpret_cast<char*>(data.data()),data.size())));
        auto read=[&](Bytes raw) {
            JointChannelReader state;
            return state.read(plan,raw,0,kind==2,6);
        };
        auto ctrl=read(data);
        CHECK(ctrl.endBit==size);
        std::vector<QmfFrame> q(kind==2?13:11);
        for (unsigned c=0;c<5;++c) for (auto& slot:q[c]) slot.fill(c+1.);
        auto core=q;
        JointChannelDecoder reduced;
        reduced.applyCore(plan,ctrl,core,6);
        JointChannelDecoder bank;
        bank.apply(plan,ctrl,q,6);
        for (unsigned t=0;t<6;++t) {
            const double r=steep?1.:std::min(1.,(1.+t)/(two?3:6));
            const double gain=2+std::sqrt(.5);
            auto check=[&](unsigned c,double expected) {
                for (auto x:q[c][t]) CHECK(std::abs(x-expected*gain)<1e-11);
            };
            check(2,3.);
            for (unsigned side=0;side<2;++side) {
                double front=(side+1.)*r,back=(side+4.)*r;
                const double a=front*std::sqrt(2.),b=back*std::sqrt(2.);
                const double left=kind==0?.5*front:kind==1?.2*front:.6*front;
                const double surround=kind==1?.8*front:.6*back;
                auto reducedCheck=[&](unsigned channel,double expected) {
                    for (auto x:core[channel][t]) CHECK(std::abs(x-expected*gain)<1e-11);
                };
                reducedCheck(2,3.);
                reducedCheck(side,left);
                reducedCheck(3+side,surround);
                reducedCheck(5+side,front+back-left-surround);
                if (!kind) {
                    check(side,.5*front); check(5+side,.5*a);
                    check(3+side,.2*b); check(7+side,.4*b); check(9+side,.4*b);
                } else if (kind==1) {
                    check(side,.2*front); check(3+side,.4*a); check(7+side,.4*a);
                    check(5+side,.5*b); check(9+side,.5*b);
                } else {
                    check(side,.4*front); check(11+side,.2*front); check(5+side,.4*a);
                    check(3+side,.2*b); check(7+side,.4*b); check(9+side,.4*b);
                }
            }
        }
        for (unsigned j=0;j<data.size();++j) rejects([&]{read(Bytes(data).first(j));});
        auto probe=[&](const Data& alt) {
            try {CHECK(read(alt).endBit<=alt.size()*8);} catch (Error) {}
        };
        unsigned seed=cases;
        for (unsigned j=0;j<size;++j) {
            auto alt=data;
            alt[j/8]^=128>>(j%8);
            probe(alt);
        }
        for (unsigned j=0;j<20;++j) {
            auto alt=data;
            for (auto& x:alt) {seed=1664525u*seed+1013904223u;x=seed>>24;}
            probe(alt);
        }
        ++cases;
    }
    CHECK(cases==48);
}
