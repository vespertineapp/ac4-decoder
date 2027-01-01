#pragma once
#include "movie_fixture.hpp"
#include <array>
#include <cstring>

namespace test {
// A logical file with an optional unreadable gap before byte split. No
// request may cross the gap or escape the declared 64-bit address space.
struct MovieProbe {
    Data bytes;
    size_t split{};
    uint64_t gap{};
    size_t calls{},transferred{},largest{},shortRead=SIZE_MAX;
    bool escaped{};
    static size_t read(void* context,uint64_t offset,uint8_t* dst,size_t n) {
        auto& p=*static_cast<MovieProbe*>(context);
        if (p.calls++==p.shortRead) return n-1;
        if (offset>=p.split+p.gap) offset-=p.gap;
        else if (offset>p.split || n>p.split-offset) {p.escaped=true;return 0;}
        if (offset>p.bytes.size() || n>p.bytes.size()-offset) {p.escaped=true;return 0;}
        p.transferred+=n;
        p.largest=std::max(p.largest,n);
        std::memcpy(dst,p.bytes.data()+offset,n);
        return n;
    }
    VAC4Reader reader() {
        VAC4Reader r{};
        r.context=this;
        r.size=bytes.size()+gap;
        r.read_at=read;
        return r;
    }
    void sparsePrefix() {
        bytes=join({box("free",{},true),bytes});
        split=16;
        gap=uint64_t(1)<<32;
        set(bytes,"free",4,1);
    }
    void sparseMedia() {
        // The fixture has a 64-bit mdat size and 64-bit chunk offsets.
        // Insert a 4 GiB hole inside mdat, before the first audio packet.
        split=field(bytes,"mdat",12);
        gap=uint64_t(1)<<32;
        set(bytes,"mdat",4,1);
        set(bytes,"co64",12,1);
        set(bytes,"co64",20,1);
    }
};

// A silent lead-in followed by overlapping excerpts in non-linear order.
// The two co64 chunks hold three raw access units with no sync wrappers.
inline Data editedMono(const std::array<Data,3>& units) {
    auto source=fixture(true,false,13,true);
    auto ftyp=Data(source.begin(),source.begin()+field(source,"mdat",-4));
    auto mdia=Data(source.begin()+field(source,"trak",4),source.end());
    auto mdat=box("mdat",join({units[0],units[1],units[2]}),true);
    auto edits=box("edts",box("elst",words({0,4,128,~0u,65536,2834,2300,65536,
                                           1730,1300,65536,2030,3333,65536})));
    auto header=box("mvhd",words({0,0,0,48000,6722,0}));
    auto file=join({ftyp,mdat,box("moov",join({header,box("trak",join({edits,mdia}))}))});
    for (unsigned i=0;i<3;++i) set(file,"stsz",16+4*i,unsigned(units[i].size()));
    set(file,"co64",24,unsigned(ftyp.size()+16+units[0].size()+units[1].size()));
    return file;
}

inline Data fragmentInit(const Data& file,bool edited=false) {
    auto range=[&](const char* a,const char* b){
        return Data(file.begin()+field(file,a,-4),file.begin()+field(file,b,-4));
    };
    auto stbl=box("stbl",join({range("stsd","stsz"),box("stts",words({0,0})),
        box("stsz",words({0,0,0})),box("stsc",words({0,0})),box("stco",words({0,0}))}));
    auto minf=box("minf",join({range("smhd","stbl"),stbl}));
    auto mdia=box("mdia",join({range("mdhd","minf"),minf}));
    auto tkhd=box("tkhd",join({words({3,0,0,9}),Data(68)}));
    auto trak=box("trak",join({tkhd,edited?range("edts","mdia"):Data{},mdia}));
    auto trex=box("trex",words({0,9,1,2048,0,65536}));
    auto init=box("moov",join({edited?range("mvhd","trak"):Data{},trak,box("mvex",trex)}));
    return join({range("ftyp","mdat"),init});
}
}
