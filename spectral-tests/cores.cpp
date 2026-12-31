#include "asf.hpp"
#include "check.hpp"
#include <fstream>
#include <cmath>
using namespace test;

TEST(extended_channel_cores) {
    std::ifstream pack(".build/books",std::ios::binary);
    Data tables(std::istreambuf_iterator<char>(pack),{});
    MusicAsf d(tables);
    std::ifstream f(".build/extended-cores",std::ios::binary);
    CHECK(f);
    unsigned total=0;
    while (f.peek()!=EOF) {
        const unsigned mode=f.get(),tool=f.get(),count=f.get(),comp=f.get();
        uint16_t size{};
        CHECK(bool(f.read(reinterpret_cast<char*>(&size),2)) && count<=24);
        Data data((size+7)/8);
        CHECK(bool(f.read(reinterpret_cast<char*>(data.data()),data.size())));
        auto output=d.core(data,mode,0,2048);
        CHECK(output.channels==count && output.config.codec==tool);
        CHECK(output.config.start==3 && output.config.stop==1);
        CHECK(output.compand.count==comp && output.compand.average==(comp>0));
        CHECK(output.consumed==size);
        for (size_t c=0;c<count;++c) {
            double val{};
            CHECK(bool(f.read(reinterpret_cast<char*>(&val),sizeof(val))));
            CHECK(output.lines[c][0]==val);
            for (unsigned j=1;j<2048;++j) CHECK(output.lines[c][j]==0);
        }
        for (size_t j=0;j<data.size();++j)
            rejects([&]{d.core(Bytes(data).first(j),mode,0,2048);});
        auto probe=[&](const Data& alt) {
            try {
                auto out=d.core(alt,mode,0,2048);
                CHECK(out.consumed<=alt.size()*8);
            } catch (Error) {}
        };
        if (total%4==0) for (unsigned j=0;j<size;++j) {
            Data alt=data;
            alt[j/8]^=128>>(j%8);
            probe(alt);
        }
        unsigned seed=total;
        for (unsigned j=0;j<20;++j) {
            Data alt(data.size());
            for (auto& x:alt) { seed=1664525u*seed+1013904223u; x=seed>>24; }
            probe(alt);
        }
        ++total;
    }
    std::printf("Extended spectral elements %u\n",total);
    CHECK(total>=120);
}

TEST(side_master_remap) {
    std::ifstream pack(".build/books",std::ios::binary);
    Data tables(std::istreambuf_iterator<char>(pack),{});
    MusicAsf d(tables);
    for (auto independent:{true,false}) {
        Writer w;
        w.put(3,2); // 5.0 partial coupling
        if (independent) { w.put(15,0x30); w.put(6,3); }
        w.put(5,0b00101); // separate companding, average enabled
        w.put(1,0); w.put(1,0); // two unlinked tracks
        w.put(1,1); w.put(6,5); // five bands, long window
        w.put(1,0); w.put(4,15); w.put(6,3); w.put(1,1); // half length, three bands
        auto zeros=[&](unsigned count) {
            w.put(4,0); w.put(5,count-1); w.put(8,100); w.put(1,0);
        };
        zeros(5); zeros(3);
        w.put(5,5); w.put(4,0);
        zeros(5); zeros(3); // five equal-width low bands require three at half length
        w.put(1,0); w.put(1,1); w.put(6,1); zeros(1);
        auto out=d.core(w.data,3,independent?0:1,2048,1,{},independent);
        CHECK(out.config.couplingStart==4 && out.config.preflat==false);
        CHECK(out.compand.average && !out.compand.enabled[0] && out.compand.enabled[1]);
        CHECK(out.windows[4]==std::vector<unsigned>({1024,1024}));
        CHECK(out.consumed==w.count);
    }
}
