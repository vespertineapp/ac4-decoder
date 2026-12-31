#include "check.hpp"
#include "music.hpp"
#include <cmath>
#include <fstream>
using namespace test;
namespace {
Data load(const char* file) {
    std::ifstream input(file,std::ios::binary);
    return Data(std::istreambuf_iterator<char>(input),{});
}
}
TEST(controls_together) {
    auto books=load(".build/books"),window=load(".build/qmf"),metadata=load(".build/metadata");
    for (unsigned flags=0;flags<=16;++flags) {
        std::ifstream f(".build/playback",std::ios::binary);
        Music music(books,window);
        PlaybackOptions options;
        if (flags&1) options.target=-30;
        if (flags&2) options.dynamics=true;
        if (flags&4) options.enhancement=6;
        if (flags&8) options.stereo=1;
        if (flags<16) music.configure(metadata,options);
        std::vector<float> out;
        for (unsigned j=0;j<6;++j) {
            unsigned size;
            CHECK(f.read(reinterpret_cast<char*>(&size),4) && size<1000);
            Data frame(size);
            CHECK(f.read(reinterpret_cast<char*>(frame.data()),size));
            auto block=music.decode(frame);
            if (flags<16) CHECK(music.metadata().level.dialnorm==-24);
            out.insert(out.end(),block.begin(),block.end());
        }
        const unsigned channels=flags&8?2:6;
        CHECK(music.channelCount()==channels && out.size()==6*2048*channels);
        std::vector<float> expected(6*2048*6);
        CHECK(f.read(reinterpret_cast<char*>(expected.data()),expected.size()*4));
        double maximum=0,diff=0;
        for (unsigned i=8192;i<12288;++i) for (unsigned c=0;c<channels;++c) {
            auto get=[&](unsigned k) {
                double x=expected[12288*k+i-1313];
                if ((flags&4) && k==2) x*=std::pow(10.,.3);
                if (flags&1) x*=.5;
                if ((flags&2) && !(flags&1)) x*=.5;
                return x;
            };
            auto y=get(c);
            if (channels==2) y+=(get(2)+get(3+c))/std::sqrt(2.);
            maximum=std::max(maximum,std::abs(y));
            diff=std::max(diff,std::abs(out[i*channels+c]-y));
        }
        CHECK(maximum>0 && diff<.004*maximum);
    }
}
TEST(immersive_channel_identity) {
    auto books=load(".build/metadata");
    PlaybackOptions options;
    options.channels=ChannelTarget::sevenFour;
    for (unsigned mode=11;mode<=14;++mode) {
        Playback mix(books,options);
        const bool low=mode%2==0;
        std::vector<float> input(mode*mode);
        for (unsigned t=0;t<mode;++t) input[t*mode+t]=1;
        auto output=mix.render(input,mode,false);
        const auto n=11u+low;
        CHECK(output.size()==n*mode);
        for (unsigned t=0;t<mode;++t) {
            // S-CPL and A-JCC return Tfl/Tfr at indices 5/6 and Lb/Rb at 7/8.
            auto speaker=t;
            if (t>=5 && t<=8) speaker=t<7?t+2:t-2;
            if (mode>=13 && t>=11) speaker=t==13?11:t-11;
            for (unsigned j=0;j<n;++j) CHECK(output[t*n+j]==(j==speaker?1.f:0.f));
        }
    }
}
TEST(reduced_speaker_mix) {
    std::ifstream f(".build/core-programs",std::ios::binary);
    std::vector<double> unit(10240);
    CHECK(f.read(reinterpret_cast<char*>(unit.data()),81920));
    for (unsigned m=11;m<=14;++m) {
        unsigned low=!(m%2);
        Data raw[5];
        for (auto& bytes:raw) {
            uint16_t n;
            CHECK(f.read(reinterpret_cast<char*>(&n),2));
            bytes.resize(n);
            CHECK(f.read(reinterpret_cast<char*>(bytes.data()),n));
        }
        std::vector<double> x(7+low);
        CHECK(f.read(reinterpret_cast<char*>(x.data()),x.size()*8));
        for (unsigned option=0;option<4;++option) {
            Music music(load(".build/books"),load(".build/qmf"),load(".build/aspx"));
            music.selectCore();
            PlaybackOptions o;
            if (!option) o.channels=ChannelTarget::fiveTwo;
            if (option==1) o.channels=ChannelTarget::five;
            if (option==2) o.stereo=1;
            if (option==3) o.target=-30;
            music.configure(load(".build/metadata"),o);
            std::vector<float> out;
            for (auto& packet:raw) out=music.decode(packet);
            auto y=x;
            if (option==1 || option==2) {
                for (unsigned c=0;c<2;++c) y[3+c]+=x[5+c];
                if (low) y[5]=x.back();
                y.resize(5+low);
            }
            if (option==2) {
                for (unsigned c=0;c<2;++c) y[c]+=(x[2]+y[c+3])/std::sqrt(2.);
                y.resize(2);
            }
            CHECK(out.size()==2048*y.size() && music.channelCount()==y.size());
            for (unsigned c=0;c<y.size();++c) {
                double scale=y[c]*(option==0?2.:option==2?1.:.5);
                double peak=0,error=0;
                for (unsigned j=0;j<2048;++j) {
                    double v=unit[8192+j-1313]*scale;
                    peak=std::max(peak,std::abs(v));
                    error=std::max(error,std::abs(v-out[j*y.size()+c]));
                }
                CHECK(error<.005*peak+1e-11);
            }
        }
    }
}
