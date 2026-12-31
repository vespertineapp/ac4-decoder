#include "check.hpp"
#include "timeline.hpp"
#include <cmath>
#include <fstream>
using namespace test;
namespace {
Data layerTable(const char* name) {
    std::ifstream f(name,std::ios::binary);
    return Data(std::istreambuf_iterator<char>(f),{});
}
ObjectProgram combined(unsigned n) {
    return ObjectProgram(layerTable(".build/books"),layerTable(".build/qmf"),layerTable(".build/aspx"),
        layerTable(".build/acpl"),layerTable(".build/ajoc"),layerTable(".build/oamd"),layerTable(".build/isf"),0,n);
}
}
TEST(multi_element_objects) {
    std::ifstream f(".build/layers",std::ios::binary);
    std::vector<double> wave(8192);
    CHECK(f.read(reinterpret_cast<char*>(wave.data()),65536));
    for (unsigned mixed=0;mixed<2;++mixed) {
        const unsigned count=3+mixed;
        std::vector<Data> frames;
        for (unsigned i=0;i<4;++i) {
            uint16_t n;
            CHECK(f.read(reinterpret_cast<char*>(&n),2));
            Data body(n);
            CHECK(f.read(reinterpret_cast<char*>(body.data()),n));
            auto head=parse(body);
            CHECK(head.groups[0].audio.size()==2+mixed && head.streams.size()==3+mixed*2);
            frames.push_back(body);
        }
        std::vector<double> gain(count);
        CHECK(f.read(reinterpret_cast<char*>(gain.data()),8*count));
        for (unsigned speakers:{0,6,12,16}) {
            auto program=combined(speakers);
            unsigned width=speakers?speakers:count;
            std::vector<float> result;
            for (const auto& x:frames) {
                auto block=program.decode(x);
                CHECK(program.objectCount()==count && program.channelCount()==width);
                result.insert(result.end(),block.begin(),block.end());
            }
            CHECK(program.updateCount()==4*(2+mixed) && result.size()==8192*width);
            auto layers=program.metadata();
            CHECK(layers.size()==2+mixed);
            for (const auto& layer:layers) {
                CHECK(layer.properties.blocks.size()==1);
                const auto element=layer.tracks.front().element;
                const auto& change=layer.properties.blocks[0];
                CHECK(change.time.sample==(element==1+mixed?96u:0u));
                CHECK(layer.columns.front()==element);
                CHECK(change.objects.size()==layer.columns.size());
            }
            for (unsigned c=0;c<width;++c) {
                if (speakers && c!=3) continue;
                double peak=0,error=0;
                for (unsigned t=4096;t<8192;++t) {
                    double expected=wave[t-1313]*gain[speakers?count-2:c];
                    peak=std::max(peak,std::abs(expected));
                    error=std::max(error,std::abs(result[t*width+c]-expected));
                }
                CHECK(peak>0 && error<.004*peak);
            }
        }
    }
}

TEST(object_layer_mutations) {
    std::ifstream input(".build/layers",std::ios::binary);
    input.seekg(65536);
    Data raw;
    for (unsigned i=0;i<=4;++i) {
        if (i==4) input.seekg(24,std::ios::cur);
        uint16_t size;
        CHECK(input.read(reinterpret_cast<char*>(&size),2));
        raw.resize(size);
        CHECK(input.read(reinterpret_cast<char*>(raw.data()),size));
    }
    auto initial=combined(12);
    for (unsigned i=0;i<raw.size();++i) rejects([&]{auto m=initial;m.decode(Bytes(raw).first(i));});
    auto check=[&](Bytes bytes) {
        auto m=initial;
        try {
            for (float sample:m.decode(bytes)) CHECK(std::isfinite(sample));
        } catch (Error) {}
    };
    for (unsigned i=0;i<8*raw.size();++i) {
        Data corrupted=raw;
        corrupted[i/8]^=128>>(i%8);
        check(corrupted);
    }
    unsigned seed=1717;
    for (unsigned i=0;i<1000;++i) {
        Data bytes(i%256);
        for (auto& x:bytes) x=(seed=seed*1664525+1013904223)>>24;
        check(bytes);
    }
}
