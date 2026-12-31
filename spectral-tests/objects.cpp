#include "check.hpp"
#include "objects.hpp"
#include <fstream>
#include <cmath>
using namespace test;
namespace {
Data file(const char* name) {
    std::ifstream f(name,std::ios::binary);
    return Data(std::istreambuf_iterator<char>(f),{});
}
}
TEST(direct_objects) {
    auto books=file(".build/books"),window=file(".build/qmf"),aspx=file(".build/aspx"),acpl=file(".build/acpl");
    std::ifstream f(".build/direct",std::ios::binary);
    std::array<double,6144> unit;
    f.seekg(-std::streamoff(sizeof(unit)),std::ios::end);
    CHECK(f.read(reinterpret_cast<char*>(unit.data()),sizeof(unit)));f.seekg(0);
    for (unsigned example=0;example<9;++example) {
        DirectDecoder decoder(books,window,aspx,acpl,file(".build/oamd"));
        std::vector<float> signal;
        std::vector<ObjectTrack> tracks;
        for (unsigned j=0;j<3;++j) {
            uint16_t length;
            CHECK(f.read(reinterpret_cast<char*>(&length),2));
            Data raw(length);
            CHECK(f.read(reinterpret_cast<char*>(raw.data()),length));
            auto result=decoder.decode(raw,0);
            CHECK(result.length==2048);
            tracks=result.tracks;
            CHECK(result.metadata.blocks.size()==1);
            auto& block=result.metadata.blocks[0];
            CHECK(block.objects.size()==tracks.size() && block.time.ramp==512);
            CHECK(block.objects.at(0).active && block.objects.at(0).gainDb==0);
            if (!tracks.back().low()) {
                auto index=tracks.size()-1-tracks.front().low();
                CHECK(block.objects.back().x==(31+index+j)/62.);
            }
            signal.insert(signal.end(),result.samples.begin(),result.samples.end());
        }
        unsigned count=f.get(),low=f.get();
        CHECK(tracks.size()==count && tracks.front().low()==low);
        CHECK(signal.size()==6144*count);
        for (unsigned c=0;c<count;++c) {
            double scale;
            CHECK(f.read(reinterpret_cast<char*>(&scale),8));
            double diff=0,peak=0;
            for (unsigned i=1313;i<6144;++i) {
                double y=scale*unit[i-1313];
                peak=std::max(peak,std::abs(y));
                diff=std::max(diff,std::abs(signal[count*i+c]-y));
            }
            CHECK(peak>0 && diff<.004*peak);
        }
    }
}
