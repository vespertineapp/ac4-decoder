#include "check.hpp"
#include "music.hpp"
#include <fstream>
#include <cmath>
using namespace test;
TEST(immersive_enhancement_synthesis) {
    auto read=[](const char* name) {
        std::ifstream f(std::string(".build/")+name,std::ios::binary);
        return Data(std::istreambuf_iterator<char>(f),{});
    };
    std::ifstream f(".build/dialogue-core",std::ios::binary);
    std::vector<double> wave(10240);
    CHECK(f.read(reinterpret_cast<char*>(wave.data()),81920));
    for (unsigned mode=11;mode<=14;++mode) for (unsigned codec=1;codec<=4;++codec) {
        Music decoder(read("books"),read("qmf"),read("aspx"),read("acpl"));
        decoder.selectCore();
        PlaybackOptions options;
        options.enhancement=9;
        options.dynamics=(mode%2==0);
        decoder.configure(read("metadata"),options);
        std::vector<float> audio;
        for (int frame=0;frame<5;++frame) {
            uint16_t size;
            CHECK(f.read(reinterpret_cast<char*>(&size),2));
            Data raw(size);
            CHECK(f.read(reinterpret_cast<char*>(raw.data()),size));
            audio=decoder.decode(raw);
        }
        auto width=7+unsigned(mode%2==0);
        CHECK(audio.size()==width*2048);
        const double extra=std::pow(10.,.3)-1;
        const double dry=codec==4?(2+std::sqrt(.5))*(mode>12?.6:.5):2;
        const double wet=mode<=12?.5*dry:codec<3?dry:codec==3?1.:.4;
        for (unsigned c=0;c<2;++c) {
            double error=0,peak=0;
            for (unsigned t=0;t<2048;++t) {
                double y=wave[8192+t-1313]*(dry+(c?0:wet*extra))*(options.dynamics?.5:1.);
                peak=std::max(peak,std::abs(y));
                error=std::max(error,std::abs(y-audio[t*width+c]));
            }
            CHECK(error<.005*peak);
        }
    }
}
TEST(core_dialogue_products) {
    for (bool steep:{false,true}) for (unsigned count:{1,2}) {
        DialogueFrame control;
        control.maximum=6;
        control.count=2;
        control.route[1]=1;
        control.bands=1;
        control.param[0][0]=control.param[1][0]=1;
        CoreDialogue front;
        front.input.resize(3);
        for (auto& v:front.input) for (auto& slot:v) slot.fill(2.);
        for (unsigned j=0;j<2;++j) {
            auto& grid=front.grid[j];
            grid.count=count;
            grid.steep=steep;
            grid.times[0]=j?0:2;
            grid.times[1]=j?7:3;
            grid.values[0].fill(.75);
            grid.values[1].fill(.25);
        }
        DialogueSynthesis synth;
        for (unsigned packet=0;packet<2;++packet) {
            std::vector<QmfFrame> q(3);
            synth.applyCore(control,q,8,6,front);
            for (unsigned t=0;t<8;++t) for (unsigned c=0;c<2;++c) {
                double gain=std::pow(10.,.3)-1;
                double u=(t+1)/8.;
                double de=packet?1.:u;
                double last=packet?(count==1?.75:.25):0;
                double mid=(packet?1.:.5)*.75;
                double value=0;
                if (steep) {
                    double factor=c || t>=2?.75:last;
                    if (count==2 && t>=(c?7u:3u)) factor=.25;
                    value=de*factor;
                } else if (count==1) value=last*(1-u)+.75*u;
                else if (t<4) value=last*(1-2*u)+mid*2*u;
                else value=mid*(2-2*u)+.25*(2*u-1);
                CHECK(std::abs(q[c][t][0]-2*gain*value)<1e-11);
                CHECK(q[c][t][1]==std::complex<double>{});
            }
        }
    }
}
