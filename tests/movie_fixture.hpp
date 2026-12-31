#pragma once
#include "check.hpp"
#include "movie.hpp"
#include <algorithm>
#include <string_view>
namespace test {
inline Data join(std::initializer_list<Data> parts) {
    Data out;
    for (auto& part : parts) out.insert(out.end(),part.begin(),part.end());
    return out;
}
inline Data words(std::initializer_list<unsigned> values) {
    Writer w;
    for (auto n : values) w.put(32,n);
    return w.data;
}
inline Data box(std::string_view type, Data contents, bool large=false) {
    CHECK(type.size()==4);
    const auto n=unsigned(contents.size());
    return join({words({large?1:n+8}), Data(type.begin(),type.end()),
                 large ? words({0,n+16}) : Data{}, contents});
}
inline size_t field(const Data& file, std::string_view name, int delta=4) {
    auto i=std::search(file.begin(),file.end(),name.begin(),name.end());
    CHECK(i!=file.end());
    return size_t(i-file.begin()+delta);
}
inline void set(Data& file, std::string_view name, int delta, unsigned value) {
    auto start=field(file,name,delta);
    for (unsigned i=0; i<4; ++i) file.at(start+i)=value>>(24-8*i);
}
inline Data fixture(bool wide=false, bool fixed=false, unsigned rate=13, bool all=false) {
    Writer config;
    config.put(3,1); config.put(7,0); config.put(1,1); config.put(4,rate);
    config.put(9,0); config.put(2,0); config.put(32,0); config.put(32,0); config.put(6,0);
    auto ac=box("ac-4",join({words({0,1,0,0,0x00020010,0,48000u<<16}),
                              box("dac4",config.data)}));
    auto stsd=box("stsd",join({words({0,1}),ac}));
    auto stsc=box("stsc",words({0,2,1,2,1,2,1,1}));
    auto stss=all ? Data{} : box("stss",words({0,2,1,3}));
    auto timescale=rate==3 ? 240000u : 48000u;
    auto delta=rate==3 ? 8008u : 2048u;
    auto stts=box("stts",words({0,1,3,delta}));
    Data payload;
    unsigned length=0;
    for (unsigned i=0;i<3;++i) {
        Writer w;
        w.prefix(0,rate,i,0,0,true,-1,all || i!=1);
        auto raw=w.finish({1u+(fixed ? 0 : i)});
        if (i==0) length=unsigned(raw.size());
        payload.insert(payload.end(),raw.begin(),raw.end());
        if (i==1) payload.push_back(0xff); // gap between chunks
    }
    auto stsz=box("stsz",fixed ? words({0,length,3}) : words({0,0,3,length,length+1,length+2}));
    auto ftyp=box("ftyp",words({0x69736f6d,0,0x69736f6d}));
    auto first=unsigned(ftyp.size())+(wide?16:8);
    unsigned last=first+2*length+(fixed?1:2);
    auto offsets=wide ? box("co64",words({0,2,0,first,0,last})) : box("stco",words({0,2,first,last}));
    auto stbl=box("stbl",join({stsd,stsz,stsc,offsets,stts,stss}));
    auto ref=box("dref",join({words({0,1}),box("url ",words({1}))}));
    auto minf=box("minf",join({box("smhd",words({0,0})),box("dinf",ref),stbl}));
    auto mdhd=box("mdhd",words({0,0,0,timescale,delta*3,0}));
    auto hdlr=box("hdlr",words({0,0,0x736f756e,0,0,0,0}));
    auto trak=box("trak",box("mdia",join({mdhd,hdlr,minf})));
    return join({ftyp,box("mdat",payload,wide),box("moov",trak,wide)});
}
}
