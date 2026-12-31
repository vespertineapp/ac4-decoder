#include "check.hpp"
#include "coded_objects.hpp"
#include "scene.hpp"
#include <fstream>
#include <random>
#include <cmath>
using namespace test;
TEST(damaged_object_elements) {
    auto read=[](const char* name) {
        std::ifstream f(name,std::ios::binary);
        return Data(std::istreambuf_iterator<char>(f),{});
    };
    auto books=read(".build/books"),qmf=read(".build/qmf"),aspx=read(".build/aspx"),
         acpl=read(".build/acpl"),ajoc=read(".build/ajoc"),oamd=read(".build/oamd");
    std::mt19937 random(1831);
    for (bool coded:{false,true}) {
        std::ifstream f(coded?".build/coded-objects":".build/direct",std::ios::binary);
        if (coded) f.seekg(8192*8);
        uint16_t size;
        CHECK(f.read(reinterpret_cast<char*>(&size),2));
        Data frame(size);
        CHECK(f.read(reinterpret_cast<char*>(frame.data()),size));
        auto decode=[&](Bytes bytes) {
            auto a=coded?CodedObjectDecoder(books,qmf,aspx,acpl,ajoc,oamd).decode(bytes,0)
                        :DirectDecoder(books,qmf,aspx,acpl,oamd).decode(bytes,0);
            auto block=Scene(6).render(a);
            for (float x:block) CHECK(std::isfinite(x));
        };
        decode(frame);
        for (size_t k=0;k<size;++k) rejects([&]{decode(Bytes(frame).first(k));});
        for (unsigned k=0;k<size*8u+128;++k) {
            auto d=frame;
            if (k<size*8u) d[k/8]^=128>>(k%8);
            else for (auto& v:d) v=uint8_t(random());
            try {decode(d);} catch(Error) {}
        }
    }
}
