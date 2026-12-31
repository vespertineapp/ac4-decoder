#include "movie_fixture.hpp"
#include "recovery.hpp"
#include <random>
using namespace test;
namespace {
Data unit(unsigned seq,bool key=true) {
    Writer w;
    w.prefix(0,13,seq,0,0,true,-1,key);
    auto raw=w.finish();
    return join({Data{0xac,0x40,0,uint8_t(raw.size())},raw});
}
}
TEST(repair_false_sync_flags) {
    auto bytes=fixture();
    set(bytes,"stss",16,2);
    rejects([&]{movie(bytes);},Error::syncConflict);
    auto m=movie(bytes,SyncPolicy::fromToc);
    CHECK(m.repaired==2 && m.samples[0].independent && !m.samples[1].independent && m.samples[2].independent);
    set(bytes,"stts",16,1);
    rejects([&]{movie(bytes,SyncPolicy::fromToc);});
}
TEST(raw_tag_and_resync) {
    Data tag{'I','D','3',4,0,0,0,0,0,5,'X',0xac,0x40,255,255};
    auto bytes=join({tag,unit(1),tag,unit(2,false),unit(3)});
    auto x=scanRaw(bytes);
    CHECK(x.tags==2 && x.frames.size()==3 && !x.discarded);
    CHECK(x.frames[0].offset==tag.size()+4 && x.frames[1].sequence==2 && !x.frames[1].independent);
    auto corrupt=unit(2,false);
    corrupt[1]=0x41;
    corrupt.push_back(0);
    corrupt.push_back(0);
    auto bad=join({unit(1),corrupt,Data{0xac,0x40,0xff,0xff,0xff,0xff,0xff},unit(3,false),unit(4),unit(5)});
    rejects([&]{scanRaw(bad);},Error::crc);
    auto recovered=scanRaw(bad,true);
    CHECK(recovered.discarded==corrupt.size()+7 && recovered.frames.size()==4);
    CHECK(recovered.frames[1].missing==1 && recovered.frames[1].sequence==3);
    CHECK(recovered.frames[2].independent && !recovered.frames[2].missing);
    auto rollover=scanRaw(join({unit(1019),unit(2)}),true);
    CHECK(rollover.frames[1].missing==2);
    auto truncated=unit(4);truncated.pop_back();
    rejects([&]{scanRaw(join({unit(3),truncated}));});
    CHECK(scanRaw(join({unit(3),truncated}),true).discarded==truncated.size());
    for (size_t i=0;i<tag.size();++i) rejects([&]{scanRaw(Bytes(tag).first(i));});
    std::mt19937 rng(31);
    for (unsigned k=0;k<10000;++k) {
        Data d=k%2?bad:bytes;
        if (k<16*d.size()) d[k/16]^=1<<(k/2%8);
        else for (auto& x:d) x=uint8_t(rng());
        for (bool repair:{true,false}) try {
            for (auto& frame:scanRaw(d,repair).frames) CHECK(frame.offset+frame.size<=d.size());
        } catch(Error) {}
    }
}
