#include "check.hpp"
#include "timeline.hpp"
#include <fstream>
#include <cmath>
#include <random>
using namespace test;
namespace {
Data packCore(const char* name) {
    std::ifstream f(std::string(".build/")+name,std::ios::binary);
    CHECK(f);
    return Data(std::istreambuf_iterator<char>(f),{});
}
}
TEST(ajoc_reduced_output) {
    ObjectProgram initial(packCore("books"),packCore("qmf"),packCore("aspx"),packCore("acpl"),
        packCore("ajoc"),packCore("oamd"),packCore("isf"),0,0);
    initial.selectCore();
    std::ifstream f(".build/coded-core",std::ios::binary);
    std::vector<double> wave(8192);
    CHECK(f.read(reinterpret_cast<char*>(wave.data()),65536));
    unsigned seen=0;
    Data example;
    for (int count=1;count<=16;++count) for (int fixed=0;fixed<1+(count==5);++fixed)
        for (int low=0;low<=1;++low) for (int boost=0;boost<=1;++boost) {
            auto p=initial;
            if (boost) p.enhance(12);
            std::vector<float> result;
            for (unsigned i=0;i<4;++i) {
                uint16_t n;
                CHECK(f.read(reinterpret_cast<char*>(&n),2));
                Data raw(n);
                CHECK(f.read(reinterpret_cast<char*>(raw.data()),n));
                if (count==3 && low && boost && !i) example=raw;
                auto block=p.decode(raw);
                CHECK(p.metadata().size()==1 && p.channelCount()==unsigned(count+low));
                const auto& layer=p.metadata()[0];
                CHECK(layer.tracks.size()==p.channelCount());
                CHECK(layer.properties.blocks.size()==unsigned(!fixed));
                if (low) CHECK(layer.tracks[fixed?3:0].low());
                if (fixed) CHECK(layer.tracks[0].anchor==Anchor::Left && layer.tracks.back().anchor==Anchor::SideRight);
                else CHECK(layer.tracks.back().anchor==Anchor::Dynamic);
                result.insert(result.end(),block.begin(),block.end());
            }
            rejects([&]{p.selectCore();});
            rejects([&]{p.enhance(2);});
            CHECK(f.get()==count && f.get()==low && f.get()==fixed && f.get()==boost);
            CHECK(result.size()==wave.size()*p.channelCount());
            for (unsigned c=0;c<p.channelCount();++c) {
                double gain,peak=0,error=0;
                CHECK(f.read(reinterpret_cast<char*>(&gain),8));
                // The core dialogue downmix ramps from zero across the first
                // aligned frame. Allow one synthesis frame after its endpoint.
                const unsigned start=(boost && c==unsigned(fixed?0:low))?6144:4096;
                for (unsigned i=start;i<wave.size();++i) {
                    double v=wave[i-1313]*gain;
                    peak=std::max(peak,std::abs(v));
                    error=std::max(error,std::abs(v-result[i*p.channelCount()+c]));
                }
                CHECK(error<.005*peak+1e-9);
            }
            ++seen;
        }
    CHECK(f.peek()==EOF && seen==68 && !example.empty());
    auto probe=[&](Bytes raw) {
        auto copy=initial;
        copy.enhance(7);
        try {for (float s:copy.decode(raw)) CHECK(std::isfinite(s));} catch (Error) {}
    };
    for (unsigned i=0;i<example.size();++i) rejects([&]{auto p=initial;p.decode(Bytes(example).first(i));});
    for (unsigned i=0;i<example.size()*8;++i) {
        auto bytes=example;
        bytes[i/8]^=128>>(i%8);
        probe(bytes);
    }
    std::mt19937 rng(8791);
    for (unsigned i=0;i<1500;++i) {
        Data bytes(rng()%480);
        for (auto& x:bytes) x=rng();
        probe(bytes);
    }
}
TEST(core_dialogue_interpolation) {
    AjocSynthesis synth;
    AjocPacket p;
    p.inputs=2;p.outputs=2;p.maximum=6;p.decorrelators=2;
    p.dialogue={{1,{.75,.5}}};
    auto& start=p.points.emplace_back();
    start.duration=8;
    start.matrix.resize(8);
    start.matrix[4].fill(2);
    start.matrix[5].fill(-.5);
    start.matrix[6].fill(3);
    std::vector<QmfFrame> x(2);
    for (auto& slot:x[0]) slot.fill({1,2});
    for (auto& slot:x[1]) slot.fill({-1,0});
    for (unsigned i=0;i<2;++i) {
        auto y=synth.core(p,x,4,9);
        for (unsigned t=0;t<4;++t) {
            // II 5.7.3.4 includes the left endpoint. The independent
            // downmix clock in 5.8.2.4 still advances on the first slot.
            double matrix=(4*i+t)/8.;
            double ratio=(t+1)/4.;
            double h=i?.75-.25*ratio:.75*ratio;
            auto expected=x[0][t][6]+h*matrix*(std::pow(10.,.3)-1)*std::complex<double>(2.5,4);
            CHECK(std::abs(y[0][t][6]-expected)<1e-12);
        }
        p.points.clear();
        p.dialogue[0].downmix[0]=.5;
    }
}
