#include "check.hpp"
#include "coded_objects.hpp"
#include <fstream>
#include <cmath>
using namespace test;
namespace {
Data book(const char* name) {
    std::ifstream f(name,std::ios::binary);
    return Data(std::istreambuf_iterator<char>(f),{});
}
}
TEST(coded_object_essence) {
    auto spectral=book(".build/books"),qmf=book(".build/qmf"),ext=book(".build/aspx");
    auto cpl=book(".build/acpl"),coded=book(".build/ajoc"),md=book(".build/oamd");
    std::ifstream f(".build/coded-objects",std::ios::binary);
    std::vector<double> unit(8192);
    CHECK(f.read(reinterpret_cast<char*>(unit.data()),unit.size()*8));
    unsigned cases=0;
    while (f.peek()!=EOF) {
        CodedObjectDecoder decoder(spectral,qmf,ext,cpl,coded,md);
        std::vector<float> out;
        for (unsigned j=0;j<4;++j) {
            uint16_t n;
            CHECK(f.read(reinterpret_cast<char*>(&n),2));
            Data bytes(n);
            CHECK(f.read(reinterpret_cast<char*>(bytes.data()),n));
            auto frame=decoder.decode(bytes,0);
            CHECK(frame.metadata.blocks.size()==1);
            auto& block=frame.metadata.blocks[0];
            CHECK(block.objects.back().x==(8.+j)/62. && block.objects.back().y==24./62);
            CHECK(frame.tracks.back().anchor==Anchor::Dynamic);
            out.insert(out.end(),frame.samples.begin(),frame.samples.end());
        }
        unsigned low=f.get();
        double x,bass;
        CHECK(f.read(reinterpret_cast<char*>(&x),8));
        CHECK(f.read(reinterpret_cast<char*>(&bass),8));
        CHECK(out.size()==8192*(1+low));
        for (unsigned c=0;c<=low;++c) {
            double peak=0,error=0;
            for (unsigned i=4096;i<8192;++i) {
                double y=unit[i-1313]*(c==low?1.0009765625*x:bass);
                peak=std::max(peak,std::abs(y));
                error=std::max(error,std::abs(y-out[(1+low)*i+c]));
            }
            CHECK(peak>0 && error<.004*peak);
        }
        cases++;
    }
    CHECK(cases==53);
}
