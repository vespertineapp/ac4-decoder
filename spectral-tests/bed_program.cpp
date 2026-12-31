#include "check.hpp"
#include "timeline.hpp"
#include <cmath>
#include <random>
#include <fstream>
using namespace test;
namespace {
ObjectProgram mixedDecoder(unsigned width) {
    auto load=[](std::string name) {
        std::ifstream f(".build/"+name,std::ios::binary);
        CHECK(f);
        return Data(std::istreambuf_iterator<char>(f),{});
    };
    ObjectProgram m(load("books"),load("qmf"),load("aspx"),load("acpl"),load("ajoc"),
                    load("oamd"),load("isf"),0,width);
    m.selectPresentationIndex(0);
    return m;
}
Data frame(std::istream& f) {
    uint16_t size;
    CHECK(f.read(reinterpret_cast<char*>(&size),2) && size<1024);
    Data raw(size);
    CHECK(f.read(reinterpret_cast<char*>(raw.data()),size));
    return raw;
}
}
TEST(bed_and_objects) {
    std::ifstream f(".build/bed-program",std::ios::binary);
    std::vector<double> wave(10240);
    CHECK(f.read(reinterpret_cast<char*>(wave.data()),wave.size()*8));
    for (unsigned k=0;k<17;++k) {
        unsigned mode=k<2?k:k<=14?k+1:k==15?0:4;
        const bool low=mode>=4 && !(mode%2),coded=k==16;
        const unsigned n=mode<=1?mode+1:mode<=4?5+low:mode<=10?7+low:mode<15?mode:24;
        std::vector<Data> frames;
        for (unsigned j=0;j<5;++j) {
            auto raw=frame(f);
            auto h=parse(raw);
            CHECK(h.presentations.size()==1 && h.groups.size()==2);
            CHECK(h.groups[0].audio[0].channelMode==mode && h.groups[1].audio[0].lfe);
            frames.push_back(std::move(raw));
        }
        std::vector<double> level(n+1+coded);
        CHECK(f.read(reinterpret_cast<char*>(level.data()),level.size()*8));
        for (unsigned width:{0,6,12,16}) {
            auto m=mixedDecoder(width);
            if (mode==15 && width) {
                rejects([&]{m.decode(frames[0]);},Error::unsupported);
                continue;
            }
            std::vector<float> pcm;
            for (auto& raw:frames) pcm=m.decode(raw);
            CHECK(m.objectCount()==level.size() && m.metadata().size()==2);
            CHECK(m.metadata()[0].tracks.size()==n && m.metadata()[1].columns.front()==n);
            CHECK(m.metadata()[1].tracks.front().low());
            const auto& bed=m.metadata()[0].tracks;
            if (mode==13 || mode==14) {
                CHECK(bed[0].anchor==Anchor::ScreenLeft && bed[1].anchor==Anchor::ScreenRight);
                CHECK(bed[11].anchor==Anchor::WideLeft && bed[12].anchor==Anchor::WideRight);
            }
            if (mode==15) {
                CHECK(bed[0].anchor==Anchor::Lfe && bed[1].anchor==Anchor::Lfe2);
                CHECK(bed[5].anchor==Anchor::TopCenter && bed[20].anchor==Anchor::BottomFrontCenter);
            }
            auto cols=width?width:level.size();
            CHECK(pcm.size()==cols*2048);
            std::vector<double> expected(cols);
            if (!width) expected=level;
            else {
                if (!coded) expected[3]+=level[n];
                if (low) expected[3]+=level[n-1];
                if (k==15) {
                    unsigned back=width==6?4:6;
                    expected[back]=expected[back+1]=level[0]/std::sqrt(2.);
                } else if (!mode) expected[2]=level[0];
                else for (unsigned c=0;c<2;++c) {
                    expected[c]=level[mode>=13?11+c:c];
                    if (mode==1) continue;
                    if (!c) expected[2]=level[2];
                    expected[4+c]=level[3+c];
                    if (mode>=5 && mode<=6) {
                        if (width==6) expected[4+c]=(level[3+c]+level[5+c])/std::sqrt(2.);
                        else expected[6+c]=level[5+c];
                    }
                    if (mode>=7 && mode<=10) {
                        if (mode<=8 && width==16) expected[8+c]=level[5+c];
                        else if (mode>8 && width>6) expected[(width==16?10:8)+c]=level[5+c];
                        else expected[c]+=level[5+c]/std::sqrt(2.);
                    }
                    if (mode>=11) {
                        if (mode>=13) {
                            if (width==6) expected[2]+=level[c];
                            else expected[c]+=level[c];
                        }
                        if (width==6)
                            expected[4+c]=(level[3+c]+level[5+c]+level[7+c]+level[9+c])/std::sqrt(2.);
                        else {
                            expected[6+c]=level[7+c];
                            expected[(width==16?10:8)+c]=level[5+c];
                            expected[(width==16?14:10)+c]=level[9+c];
                        }
                    }
                }
                for (auto& y:expected) y*=.5;
            }
            for (unsigned c=0;c<cols;++c) {
                double peak=0,diff=0;
                for (unsigned j=0;j<2048;++j) {
                    double y=wave[8192+j-1313]*expected[c];
                    peak=std::max(peak,std::abs(y));
                    diff=std::max(diff,std::abs(y-pcm[j*cols+c]));
                }
                CHECK(diff<peak*.006+1e-10);
            }
        }
    }
    CHECK(f.peek()==EOF);
}
TEST(mixed_bed_damage) {
    std::ifstream f(".build/bed-program",std::ios::binary);
    CHECK(f.seekg(10240*8));
    auto valid=frame(f);
    auto prototype=mixedDecoder(6);
    auto probe=[&](Bytes bytes) {
        try {
            auto m=prototype;
            for (auto x:m.decode(bytes)) CHECK(std::isfinite(x));
        } catch (Error) {}
    };
    for (size_t i=0;i<valid.size();++i)
        rejects([&]{auto m=prototype;m.decode(Bytes(valid).first(i));});
    for (size_t i=0;i<8*valid.size();++i) {
        auto corrupted=valid;
        corrupted[i/8]^=1<<(i%8);
        probe(corrupted);
    }
    std::mt19937 rng(711);
    for (unsigned j=0;j<256;++j) {
        Data noise(rng()%128);
        for (auto& x:noise) x=rng();
        probe(noise);
    }
}
TEST(core_bed_with_direct_object) {
    std::ifstream f(".build/bed-core",std::ios::binary);
    std::vector<double> wave(10240);
    CHECK(f.read(reinterpret_cast<char*>(wave.data()),wave.size()*8));
    for (unsigned mode=11;mode<=14;++mode) {
        std::vector<Data> frames;
        for (unsigned j=0;j<5;++j) frames.push_back(frame(f));
        const auto low=!(mode%2);
        std::vector<double> level(8+low);
        CHECK(f.read(reinterpret_cast<char*>(level.data()),level.size()*8));
        for (unsigned width:{0,6,12,16}) {
            auto m=mixedDecoder(width);
            m.selectCore();
            std::vector<float> out;
            for (auto& bytes:frames) out=m.decode(bytes);
            CHECK(m.objectCount()==level.size() && m.metadata().size()==2);
            const auto& bed=m.metadata()[0].tracks;
            CHECK(bed.size()==7u+low && bed[0].anchor==Anchor::Left && bed[1].anchor==Anchor::Right);
            CHECK(bed[5].anchor==Anchor::TopSideLeft && bed[6].anchor==Anchor::TopSideRight);
            CHECK(m.metadata()[1].tracks.front().low() && m.metadata()[1].columns.front()==bed.size());
            std::vector<double> x(width);
            if (!width) x=level;
            else {
                x[2]=level[2];
                x[3]=level.back()+(low?level[7]:0.);
                for (unsigned c=0;c<2;++c) {
                    x[c]=level[c];
                    x[4+c]=level[3+c];
                    if (width==6) x[4+c]+=level[5+c];
                    else {
                        x[(width==12?8:10)+c]=level[5+c]/std::sqrt(2.);
                        x[(width==12?10:14)+c]=level[5+c]/std::sqrt(2.);
                    }
                }
                for (auto& v:x) v*=.5;
            }
            CHECK(out.size()==2048*x.size());
            for (unsigned c=0;c<x.size();++c) {
                double peak=0.,delta=0.;
                for (unsigned j=0;j<2048;++j) {
                    double y=x[c]*wave[8192+j-1313];
                    peak=std::max(peak,std::abs(y));
                    delta=std::max(delta,std::abs(y-out[j*x.size()+c]));
                }
                CHECK(delta<peak*.006+1e-10);
            }
        }
    }
    CHECK(f.peek()==EOF);
}
TEST(core_channel_groups) {
    auto load=[](std::string name) {
        std::ifstream f(".build/"+name,std::ios::binary);
        CHECK(f);
        return Data(std::istreambuf_iterator<char>(f),{});
    };
    Music seed(load("books"),load("qmf"),load("aspx"),load("acpl"));
    seed.selectCore();
    auto md=load("metadata");
    std::ifstream f(".build/core-groups",std::ios::binary);
    std::vector<double> wave(10240);
    CHECK(f.read(reinterpret_cast<char*>(wave.data()),wave.size()*8));
    for (unsigned a=11;a<=14;++a) for (unsigned b:{0,1,2,3,4,11,12,13,14}) {
        const bool low=!(a%2) || b==4 || b==12 || b==14;
        std::vector<Data> frames;
        for (unsigned j=0;j<5;++j) frames.push_back(frame(f));
        auto h=parse(frames[0]);
        CHECK(h.groups.size()==2 && h.groups[0].audio.front().channelMode==a &&
              h.groups[1].audio.front().channelMode==b);
        std::vector<double> level(7+low);
        CHECK(f.read(reinterpret_cast<char*>(level.data()),level.size()*8));
        for (unsigned control=0;control<=2;++control) {
            Music player(seed);
            auto x=level;
            if (control) {
                PlaybackOptions opt;
                opt.dynamics=control==2;
                opt.channels=control==2?ChannelTarget::five:ChannelTarget::fiveTwo;
                player.configure(md,opt);
                if (control==2) {
                    x[3]+=x[5];x[4]+=x[6];
                    x.erase(x.begin()+5,x.begin()+7);
                    for (auto& v:x) v*=.5;
                }
            }
            std::vector<float> pcm;
            for (auto& data:frames) pcm=player.decode(data);
            CHECK(player.channelCount()==x.size() && pcm.size()==2048*x.size());
            for (unsigned c=0;c<x.size();++c) {
                double peak=0,delta=0;
                for (unsigned i=0;i<2048;++i) {
                    double y=x[c]*wave[8192+i-1313];
                    peak=std::max(peak,std::abs(y));
                    delta=std::max(delta,std::abs(y-pcm[i*x.size()+c]));
                }
                CHECK(delta<peak*.006+1e-10);
            }
        }
    }
    CHECK(f.peek()==EOF);
}
