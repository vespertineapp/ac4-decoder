#include "check.hpp"
#include "timeline.hpp"
#include <cmath>
#include <fstream>
#include <random>
using namespace test;
namespace {
Data objectBytes(const char* file) {
    std::ifstream f(std::string(".build/")+file,std::ios::binary);
    CHECK(f);
    return Data(std::istreambuf_iterator<char>(f),{});
}
ObjectProgram objectReader(unsigned width) {
    return ObjectProgram(objectBytes("books"),objectBytes("qmf"),objectBytes("aspx"),
        objectBytes("acpl"),objectBytes("ajoc"),objectBytes("oamd"),objectBytes("isf"),0,width);
}
}
TEST(shared_object_program) {
    std::ifstream expected(".build/object-options-data",std::ios::binary);
    double lines[5];
    std::vector<double> wave(10240);
    CHECK(expected.read(reinterpret_cast<char*>(lines),40));
    CHECK(expected.read(reinterpret_cast<char*>(wave.data()),81920));
    for (unsigned index=0;index<2;++index) for (unsigned width:{0,6,12,16}) {
        auto data=objectBytes("object-options-1");
        auto programme=objectReader(width);
        programme.selectPresentationId(index+1);
        const auto scan=scanRaw(data);
        CHECK(scan.frames.size()==5);
        std::vector<float> audio;
        for (auto unit:scan.frames) {
            auto pcm=programme.decode(Bytes(data).subspan(unit.offset,unit.size));
            CHECK(programme.metadata().size()==2 && programme.objectCount()==3+index);
            CHECK(programme.metadata()[1].group==1+index && programme.metadata()[1].columns[0]==2);
            auto& info=programme.presentationInfo();
            CHECK(info.commonTiming && info.level.dialnorm==-24);
            CHECK(info.groupGains && std::abs((*info.groupGains)[0]-std::pow(10.,-.3*index))<1e-12);
            audio.insert(audio.end(),pcm.begin(),pcm.end());
        }
        CHECK(programme.updateCount()==10);
        unsigned n=width?width:3+index;
        CHECK(audio.size()==10240*n);
        for (unsigned c=0;c<n;++c) {
            if (width && c!=3) continue;
            double scale=lines[c<2?c:c+index];
            if (width) scale=lines[0]*std::pow(10.,-.3*index)/2*(width==6?.5:width==12?2:1);
            double peak=0,error=0;
            for (unsigned i=4096;i<wave.size();++i) {
                double sample=wave[i-1313]*scale;
                peak=std::max(peak,std::abs(sample));
                error=std::max(error,std::abs(audio[i*n+c]-sample));
            }
            CHECK(peak>0 && error<.005*peak);
        }
        auto reader=objectReader(width);
        reader.selectPresentationIndex(index);
        Timeline fixed(objectBytes("object-options-0"),reader);
        auto excerpt=fixed.prepare(4701,2354);
        CHECK(excerpt.width()==n && excerpt.data().size()==2354*n);
        CHECK(std::equal(excerpt.data().begin(),excerpt.data().end(),audio.begin()+4701*n));
    }
}
TEST(object_program_damage) {
    auto data=objectBytes("object-level-1");
    auto frame=scanRaw(data).frames.front();
    const auto raw=Bytes(data).subspan(frame.offset,frame.size);
    auto initial=objectReader(6);
    auto bad=initial;
    bad.selectPresentationId(4);
    rejects([&]{bad.decode(raw);},Error::range);
    initial.selectPresentationIndex(1);
    initial.configure({-24,true,4,1,0});
    rejects([&]{initial.selectPresentationId(1);});
    auto probe=[&](Bytes bytes) {
        auto program=initial;
        try {for (float v:program.decode(bytes)) CHECK(std::isfinite(v));} catch (Error) {}
    };
    for (unsigned i=0;i<raw.size();++i)
        rejects([&]{auto m=initial;m.decode(raw.first(i));});
    for (unsigned i=0;i<raw.size()*8;++i) {
        Data bytes(raw.begin(),raw.end());
        bytes[i/8]^=128>>(i%8);
        probe(bytes);
    }
    std::mt19937 rng(4711);
    for (unsigned i=0;i<1000;++i) {
        Data bytes(rng()%228);
        for (auto& x:bytes) x=rng();
        probe(bytes);
    }
}
TEST(position_weighted_object_levels) {
    for (double x:{0.,.15,.5,.85,1.}) for (double y:{0.,.25,.5,.8}) for (double z:{-.2,0.,.3,.5,.8}) {
        ObjectProperties p;
        p.active=true;
        p.x=x;p.y=y;p.z=z;p.gainDb=0;
        ObjectAudio a{{{Anchor::Dynamic,0,0,0,{},false}},{1},1,{}};
        a.metadata.blocks.push_back({{0,0},{p}});
        a.metadata.common.trim[1].mode=1; // isolate programme balance
        ObjectBalance balance{.25,.125,.5};
        Scene scene(6);
        auto data=scene.render(a,balance);
        double norm=0;
        for (auto v:data) norm+=v*v;
        const double side=std::abs(2*x-1);
        const double expected=std::exp2(-2-(3-2*side)*std::max(0.,1-2*y)*std::max(0.,1-2*z));
        CHECK(std::abs(std::sqrt(norm)-expected)<1e-6);
        a.metadata.blocks.clear();
        data=scene.render(a,{1,0,0});
        norm=0;
        for (auto v:data) norm+=v*v;
        CHECK(std::abs(norm-(y>=.5 || z>=.5?1:0))<1e-6);
    }
}
TEST(object_presentation_controls) {
    auto decode=[](const char* file,unsigned width,ObjectOptions options={}) {
        auto input=objectBytes(file);
        auto reader=objectReader(width);
        reader.selectPresentationId(1);
        reader.configure(options);
        std::vector<float> out;
        for (auto u:scanRaw(input).frames) {
            auto pcm=reader.decode(Bytes(input).subspan(u.offset,u.size));
            out.insert(out.end(),pcm.begin(),pcm.end());
        }
        rejects([&]{reader.configure({});});
        return out;
    };
    auto test=[](double got,double expected) {
        CHECK(std::abs(got-expected)<3e-6*std::abs(expected)+1e-11);
    };
    ObjectOptions opt;
    opt.enhancement=10;
    auto base=decode("object-level-1",0), boosted=decode("object-level-1",0,opt);
    CHECK(base.size()==30720 && base.size()==boosted.size());
    for (unsigned i=0;i<base.size();++i)
        test(boosted[i],base[i]*(i%3==2?std::pow(10.,.3):1));
    opt.enhancement=0;
    opt.dialogueDb=-12;
    boosted=decode("object-level-1",0,opt);
    for (unsigned i=0;i<base.size();++i)
        test(boosted[i],base[i]*(i%3==2?std::pow(10.,-.6):1));
    opt={};
    opt.associatedDb=-std::numeric_limits<double>::infinity();
    auto music=decode("object-level-2",6);
    CHECK(music==decode("object-level-4",6,opt));
    opt.target=-30;
    auto quiet=decode("object-level-4",6,opt);
    auto scaled=decode("object-level-3",6);
    for (unsigned i=0;i<quiet.size();++i) {
        test(quiet[i],.5*music[i]);
        if (i%6==3) test(scaled[i],music[i]*std::pow(10.,-.15));
    }
    opt.associatedDb=1;
    rejects([&]{objectReader(6).configure(opt);});
}
