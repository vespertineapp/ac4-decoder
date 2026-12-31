#include "check.hpp"
#include "timeline.hpp"
#include <cmath>
#include <fstream>
#include <random>
using namespace test;
namespace {
Data esData(const std::string& name) {
    std::ifstream f(".build/"+name,std::ios::binary);
    CHECK(f);
    return Data(std::istreambuf_iterator<char>(f),{});
}
auto unitsOf(Bytes data) {
    std::vector<Bytes> result;
    for (auto f:scanRaw(data).frames) result.push_back(data.subspan(f.offset,f.size));
    return result;
}
}
TEST(distributed_program) {
    auto b=esData("books"),q=esData("qmf"),a=esData("aspx"),c=esData("acpl");
    std::ifstream basis(".build/es-basis",std::ios::binary);
    std::vector<double> wave(10240);
    CHECK(basis.read(reinterpret_cast<char*>(wave.data()),81920));
    for (unsigned objects:{0,1}) {
        auto stem="es-"+std::to_string(objects)+"-";
        auto first=esData(stem+"0"),second=esData(stem+"1"),third=esData(stem+"2");
        auto l=unitsOf(first),r=unitsOf(second),all=unitsOf(third);
        CHECK(l.size()==5 && r.size()==5 && all.size()==5);
        auto p=parse(l[0]).presentations.at(0);
        CHECK(p.multiPID && p.id==2 && p.groups.size()==2);
        unsigned width=objects?3:6;
        double line[6];
        std::ifstream lines(".build/"+stem+"lines",std::ios::binary);
        CHECK(lines.read(reinterpret_cast<char*>(line),8*width));
        auto run=[&](auto decoder) {
            auto same=decoder,back=decoder;
            for (unsigned j=0;j<5;++j) {
                auto x=decoder.decodeJoined(std::array{l[j],r[j]});
                CHECK(x==same.decode(all[j]));
                CHECK(x==back.decodeJoined(std::array{r[j],l[j]}));
                if (j<2) continue;
                CHECK(x.size()==2048*width);
                for (unsigned k=0;k<width;++k) {
                    double peak=0,diff=0;
                    for (unsigned t=0;t<2048;++t) {
                        double y=line[k]*wave[2048*j+t-1313];
                        peak=std::max(peak,std::abs(y));
                        diff=std::max(diff,std::abs(y-x[t*width+k]));
                    }
                    CHECK(diff<.005*peak+1e-10);
                }
            }
        };
        if (!objects) {
            Music m(b,q,a,c);
            m.selectId(2);
            run(m);
        } else {
            ObjectProgram m(b,q,a,c,esData("ajoc"),esData("oamd"),esData("isf"),0,0);
            m.selectPresentationIndex(0);
            run(m);
        }
    }
}
TEST(distributed_program_damage) {
    Music seed(esData("books"),esData("qmf"),esData("aspx"));
    auto main=esData("es-0-0"),other=esData("es-0-1"),wrong=esData("es-0-wrong");
    auto x=unitsOf(main),y=unitsOf(other);
    auto decode=[&](Bytes a,Bytes b) {
        auto m=seed;
        return m.decodeJoined(std::array{a,b});
    };
    rejects([&]{decode(x[0],x[0]);});
    rejects([&]{decode(x[0],y[1]);});
    rejects([&]{decode(x[0],unitsOf(wrong)[0]);});
    rejects([&]{auto m=seed;m.decodeJoined({});});
    std::mt19937 rng(1041);
    for (bool reverse:{false,true}) {
        auto first=reverse?y[0]:x[0],second=reverse?x[0]:y[0];
        for (size_t i=0;i<second.size();++i) rejects([&]{decode(first,second.first(i));});
        for (size_t i=0;i<second.size()*8+1200;++i) {
            Data d(second.begin(),second.end());
            if (i<8*d.size()) d[i/8]^=128>>(i%8);
            else for (auto& v:d) v=rng();
            try {
                for (auto v:decode(first,d)) CHECK(std::isfinite(v));
            } catch (Error) {}
        }
    }
}
