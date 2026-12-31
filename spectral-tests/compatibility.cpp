#include "emdf.hpp"
#include "check.hpp"
#include "music.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <random>
using namespace test;
namespace {
Data readBook(const char* path) {
    std::ifstream f(path,std::ios::binary);
    CHECK(f);
    return Data(std::istreambuf_iterator<char>(f),{});
}
// Wrap a generated five-channel + LFE signal as a version 1 bitstream.
// Version zero metadata carries its own direct gain, distinct from the program.
Data wrapped(const Data& raw,unsigned seq,unsigned version) {
    if (version==2) {
        auto legacy=raw;
        legacy[0]|=64;
        return legacy;
    }
    auto range=parse(raw).streams.at(0);
    auto first=raw.begin()+range.offset;
    Data bytes(first,first+range.size);
    if (version) {
        const unsigned body=(unsigned(bytes[0])*256+bytes[1])/2+2;
        CHECK(body<bytes.size());
        auto bit=[&](unsigned i){return (bytes.at(body+i/8)>>(7-i%8))&1;};
        unsigned n=0;
        for (unsigned i=10;i<17;++i) n=n*2+bit(i);
        CHECK(n>31);
        Writer md;
        md.put(4,0); md.put(7,n-31); md.put(1,0);
        for (unsigned i=31;i<n;++i) md.put(1,bit(18+i));
        md.put(1,0);
        bytes.resize(body);
        bytes.insert(bytes.end(),md.data.begin(),md.data.end());
    }
    Writer p;
    p.put(2,2);p.put(11,0);
    p.put(4,11);p.put(1,version);p.put(4,14);
    p.put(3,1);p.put(2,0);p.put(1,0);
    p.put(4,1);p.put(2,1);
    Writer w;
    w.prefix(1,13,seq,1);
    w.put(1,0);w.extended(3,7);w.put(2,2);w.put(3,3);w.put(12,0);
    w.put(5,unsigned(p.data.size()));w.put(1,0);
    for (auto x:p.data) w.put(8,x);
    w.put(2,0);
    Writer program;
    program.put(8,96);program.put(1,0);
    program.put(5,1);program.put(2,0);program.put(8,0);
    auto out=w.finish({unsigned(bytes.size()),unsigned(program.data.size())});
    std::copy(bytes.begin(),bytes.end(),out.end()-bytes.size()-program.data.size());
    std::copy(program.data.begin(),program.data.end(),out.end()-program.data.size());
    return out;
}
}
TEST(compatibility) {
    auto b=readBook(".build/books"),q=readBook(".build/qmf"),a=readBook(".build/aspx");
    auto meta=readBook(".build/metadata");
    for (unsigned version:{2,0,1}) {
        Music decoder(b,q,a);
        PlaybackOptions options;
        options.dynamics=true;
        options.enhancement=6;
        decoder.configure(meta,options);
        std::ifstream f(".build/playback",std::ios::binary);
        std::vector<float> pcm;
        for (unsigned i=0;i<6;++i) {
            uint32_t n;
            CHECK(f.read(reinterpret_cast<char*>(&n),4) && n<1000);
            Data raw(n);
            CHECK(f.read(reinterpret_cast<char*>(raw.data()),n));
            auto input=wrapped(raw,i,version);
            auto header=parse(input);
            CHECK(header.version==1 && header.presentations[0].version==(version!=2));
            CHECK(header.groups[0].audio[0].version==(version==1));
            pcm=decoder.decode(input);
        }
        CHECK(pcm.size()==6*2048 && decoder.metadata().level.dialnorm==-24);
        std::vector<float> reference(12288);
        for (unsigned c=0;c<6;++c) {
            CHECK(f.read(reinterpret_cast<char*>(reference.data()),reference.size()*4));
            double diff=0,peak=0;
            for (unsigned j=0;j<2048;++j) {
                double y=reference[10240+j-1313]*(version==2?.5:1.);
                if (c==2) y*=std::pow(10.,.3);
                diff=std::max(diff,std::abs(y-pcm[6*j+c]));
                peak=std::max(peak,std::abs(y));
            }
            CHECK(peak>0 && diff<peak*.004);
        }
    }
}
TEST(compatibility_damage) {
    auto b=readBook(".build/books"),q=readBook(".build/qmf"),a=readBook(".build/aspx");
    auto meta=readBook(".build/metadata");
    std::ifstream f(".build/playback",std::ios::binary);
    uint32_t n;
    CHECK(f.read(reinterpret_cast<char*>(&n),4) && n<1000);
    Data raw(n);
    CHECK(f.read(reinterpret_cast<char*>(raw.data()),n));
    Music initial(b,q,a);
    PlaybackOptions options;
    options.dynamics=true;
    options.enhancement=6;
    initial.configure(meta,options);
    auto probe=[&](Bytes x) {
        auto decoder=initial;
        try {for (float y:decoder.decode(x)) CHECK(std::isfinite(y));} catch (Error) {}
    };
    std::mt19937 rng(212);
    for (unsigned version:{2,0,1}) {
        auto input=wrapped(raw,0,version);
        for (size_t i=0;i<input.size();++i)
            rejects([&]{auto m=initial;m.decode(Bytes(input).first(i));});
        for (size_t i=0;i<8*input.size();++i) {
            auto copy=input;
            copy[i/8]^=1<<(i%8);
            probe(copy);
        }
        for (unsigned j=0;j<128;++j) {
            for (auto& byte:input) byte=rng();
            probe(input);
        }
    }
}
TEST(auxiliary_stream_decode) {
    auto b=readBook(".build/books"),q=readBook(".build/qmf"),a=readBook(".build/aspx");
    Music decoder(b,q,a),initial=decoder;
    std::ifstream f(".build/playback",std::ios::binary);
    std::vector<float> pcm;
    for (unsigned seq=0;seq<6;++seq) {
        uint32_t n;
        CHECK(f.read(reinterpret_cast<char*>(&n),4) && n<1000);
        Data raw(n);
        CHECK(f.read(reinterpret_cast<char*>(raw.data()),n));
        auto range=parse(raw).streams.at(0);
        auto start=raw.begin()+range.offset;
        Writer extra;
        extra.put(5,4);extra.put(5,1);extra.variable(8,1);
        extra.put(8,37);extra.put(5,0);
        Writer w;
        w.prefix(1,13,seq,1);
        w.put(6,32);w.put(5,0);w.put(1,1);w.put(2,1);w.put(4,0);
        w.put(4,14);w.put(4,1);w.put(4,0);
        auto data=w.finish({range.size,unsigned(extra.data.size())});
        auto at=data.end()-extra.data.size();
        std::copy(start,start+range.size,at-range.size);
        std::copy(extra.data.begin(),extra.data.end(),at);
        CHECK(parse(data).presentations.at(0).emdf==std::vector<unsigned>{1});
        pcm=decoder.decode(data);
        if (!seq) {
            data.back()=255;
            rejects([&]{auto d=initial;d.decode(data);});
            data.back()=0;
            auto header=parse(data);
            header.presentations[0].emdf[0]=0;
            rejects([&]{detail::validateAuxiliary(data,header,header.presentations[0]);});
        }
    }
    CHECK(pcm.size()==2048*6);
    std::vector<float> wave(12288);
    for (unsigned c=0;c<6;++c) {
        CHECK(f.read(reinterpret_cast<char*>(wave.data()),wave.size()*4));
        double peak=0,diff=0;
        for (unsigned j=0;j<2048;++j) {
            double y=wave[10240+j-1313];
            peak=std::max(peak,std::abs(y));
            diff=std::max(diff,std::abs(y-pcm[6*j+c]));
        }
        CHECK(peak>0 && diff<peak*.004);
    }
}
