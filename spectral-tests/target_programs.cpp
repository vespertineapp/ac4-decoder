#include "timeline.hpp"
#include "check.hpp"
#include <fstream>
#include <cmath>
using namespace test;
namespace {
Data readTarget(const std::string& path) {
    std::ifstream f(".build/"+path,std::ios::binary);
    CHECK(f);
    return Data(std::istreambuf_iterator<char>(f),{});
}
}
TEST(alternative_object_presentations) {
    for (unsigned kind=0;kind<3;++kind) {
        auto data=readTarget("target-"+std::to_string(kind));
        auto index=scanRaw(data,false);
        CHECK(index.frames.size()==5);
        std::ifstream f(".build/target-expected-"+std::to_string(kind),std::ios::binary);
        std::vector<double> expected(10240);
        CHECK(f.read(reinterpret_cast<char*>(expected.data()),81920));
        for (unsigned width:{6,12,16,0}) {
            ObjectProgram program(readTarget("books"),readTarget("qmf"),readTarget("aspx"),
                readTarget("acpl"),readTarget("ajoc"),readTarget("oamd"),readTarget("isf"),0,width);
            std::vector<float> out;
            for (auto unit:index.frames) {
                auto raw=Bytes(data).subspan(unit.offset,unit.size);
                auto pcm=program.decode(raw);
                out.insert(out.end(),pcm.begin(),pcm.end());
            }
            CHECK(program.metadata().size()==1 && program.updateCount()==5);
            const auto& item=program.metadata()[0].properties.blocks.at(0).objects.at(0);
            CHECK(item.category==1 && item.gainDb==(width==6?-6:0));
            if (width==6) CHECK(!item.x && !item.y);
            double peak=0,error=0;
            for (unsigned i=4096;i<10240;++i) {
                double power=0;
                for (unsigned j=0;j<program.channelCount();++j)
                    power+=std::pow(out[i*program.channelCount()+j],2.);
                const auto level=width==6?.5*std::pow(10.,-.3):width?.5:1.;
                const auto x=std::abs(expected[i-1313])*level;
                peak=std::max(peak,x);
                error=std::max(error,std::abs(std::sqrt(power)-x));
            }
            CHECK(peak>0 && error<peak*.004);
        }
    }
}

TEST(alternative_object_damage) {
    ObjectProgram initial(readTarget("books"),readTarget("qmf"),readTarget("aspx"),
        readTarget("acpl"),readTarget("ajoc"),readTarget("oamd"),readTarget("isf"),0,6);
    auto check=[&](Bytes bytes) {
        auto m=initial;
        try {
            for (float sample:m.decode(bytes)) CHECK(std::isfinite(sample));
        } catch (Error) {}
    };
    for (unsigned kind=0;kind<3;++kind) {
        auto data=readTarget("target-"+std::to_string(kind));
        auto unit=scanRaw(data,false).frames.front();
        auto raw=Bytes(data).subspan(unit.offset,unit.size);
        auto head=parse(raw);
        const auto& p=head.presentations.front();
        auto valid=initial;
        if (p.id) valid.selectId(*p.id);
        valid.decode(raw);
        rejects([&]{valid.selectTarget(0);});
        rejects([&]{valid.selectId(0);});
        auto bad=initial;
        bad.selectId(p.id.value_or(0)+1);
        rejects([&]{bad.decode(raw);},Error::unsupported);
        CHECK(valid.targetPlan() && valid.targetPlan()->targets.size()==3);
        CHECK(valid.targetPlan()->name==Data{65});
        for (unsigned i=0;i<raw.size();++i) rejects([&]{auto m=initial;m.decode(raw.first(i));});
        for (unsigned i=0;i<8*raw.size();++i) {
            Data corrupted(raw.begin(),raw.end());
            corrupted[i/8]^=128>>(i%8);
            check(corrupted);
        }
    }
    unsigned seed=2207;
    for (unsigned i=0;i<1000;++i) {
        Data bytes(i%256);
        for (auto& x:bytes) x=(seed=seed*1664525+1013904223)>>24;
        check(bytes);
    }
}
