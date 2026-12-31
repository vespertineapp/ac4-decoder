#include "check.hpp"
#include "playback.hpp"
#include <cmath>
#include <fstream>
using namespace test;
TEST(conventional_channels) {
    std::ifstream f(".build/metadata",std::ios::binary);
    Data metadata(std::istreambuf_iterator<char>(f),{});
    constexpr unsigned input[]={1,2,3,5,6,7,8,7,8,7,8};
    for (unsigned target=0;target<9;++target) {
        PlaybackOptions opt;
        opt.channels=ChannelTarget(target);
        Playback player(metadata,opt);
        const unsigned main=5+2*(target/3),heights=2*(target%3);
        for (unsigned mode=0;mode<=10;++mode) for (bool base:{false,true}) {
            const bool lfe=mode==4 || mode==6 || mode==8 || mode==10;
            unsigned n=input[mode],out=main+heights+lfe;
            std::vector<float> data(n*n);
            for (unsigned k=0;k<n;++k) data[k*n+k]=1;
            auto y=player.render(data,mode,base);
            CHECK(y.size()==n*out && player.width(n)==out);
            for (unsigned k=0;k<n;++k) {
                double gain=1.;
                unsigned slot=k;
                if (!mode) slot=2;
                if (lfe && k==n-1) slot=out-1;
                else if (mode==5 || mode==6) {
                    if (main==5 && k>2) {
                        slot=3+(k-3)%2;
                        gain=1/std::sqrt(2.);
                    }
                } else if (mode>=7) {
                    if (mode>=9 && heights==4) {
                        if (k>=5) slot=main+k-5;
                    } else if (k>=5) {
                        slot=k-5+3*base;
                        gain=1/std::sqrt(2.);
                    } else if (k>=3 && base) gain=1/std::sqrt(2.);
                }
                for (unsigned j=0;j<out;++j)
                    CHECK(std::abs(y[k*out+j]-(j==slot?gain:0.))<1e-6);
            }
        }
    }
}
TEST(conventional_gain_and_legacy_mono) {
    MixInfo mix;
    mix.layoutCorrections[0]=-6;
    std::array<float,1> source{1};
    auto m=conventionalMix(source,0,false,mix,ChannelTarget::five,true);
    CHECK(m.size()==5 && std::abs(m[0]-std::sqrt(.125))<1e-6 && m[1]==m[0] && m[2]==0);
    auto n=conventionalMix(source,0,false,mix,ChannelTarget::five,false);
    CHECK(n.size()==5 && n[2]==.5 && n[0]==0 && n[1]==0);
    std::array<float,6> surround{1,2,3,4,5,6};
    auto y=conventionalMix(surround,4,false,mix,ChannelTarget::five,false);
    CHECK(y.size()==6);
    for (int j=0;j<6;++j) CHECK(y[j]==.5*surround[j]);
    rejects([&]{conventionalMix(source,1,false,mix,ChannelTarget::five,false);});
    rejects([&]{conventionalMix(source,0,false,mix,ChannelTarget(9),false);});
}
