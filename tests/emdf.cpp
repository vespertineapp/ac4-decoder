#include "check.hpp"
#include "emdf.hpp"
#include "metadata.hpp"
#include <random>
using namespace test;
namespace {
void records(Writer& w,unsigned count,bool fullEnd=false) {
    for (unsigned j=0;j<count;++j) {
        w.extended(5,j==0?1:500+j,5);
        bool offset=j&1,duration=j&2,group=j&4,discard=j&8,aligned=j&16;
        w.put(1,offset);
        if (offset) w.variable(11,64567);
        w.put(1,duration);
        if (duration) w.variable(11,4100);
        w.put(1,group);
        if (group) w.variable(2,26);
        w.put(1,0);w.put(1,discard);
        if (!discard) {
            if (!offset) {
                w.put(1,aligned);
                if (aligned) w.put(2,2);
            }
            if (offset || aligned) w.put(7,115);
        }
        unsigned bytes=j==0?257:j%4;
        w.variable(8,bytes);
        for (unsigned k=0;k<bytes;++k) w.put(8,k%256);
    }
    w.put(fullEnd?20:5,0);
}
}
TEST(emdf_framing) {
    for (bool extra:{false,true}) for (unsigned n:{0,1,17,32}) {
        Writer w;
        records(w,n,extra);
        CHECK(emdfCount(w.data)==n);
        Writer audio;
        audio.put(4,0);audio.put(7,1);audio.put(3,1);
        records(audio,n,extra);
        auto md=audioMetadata(audio.data,1,1);
        CHECK(md.emdf && md.end==audio.data.size()*8 && md.payloads==n);
    }
    Writer tooLong;
    tooLong.put(5,1);tooLong.put(5,1);tooLong.variable(8,1024);
    tooLong.put(5,0);
    rejects([&]{emdfCount(tooLong.data);},Error::truncated);
    Writer junk;
    junk.put(20,1);
    rejects([&]{emdfCount(junk.data);});
}
TEST(emdf_damage) {
    Writer w;
    records(w,32);
    for (size_t i=0;i<w.data.size();++i) rejects([&]{emdfCount(Bytes(w.data).first(i));});
    auto probe=[](Bytes x) {
        try {CHECK(emdfCount(x)<=x.size()*8/19);} catch (Error) {}
    };
    for (size_t i=0;i<8*w.data.size();++i) {
        auto copy=w.data;
        copy[i/8]^=1<<(i%8);
        probe(copy);
    }
    std::mt19937 rng(79);
    for (int j=0;j<5000;++j) {
        Data blob(rng()%513);
        for (auto& x:blob) x=rng();
        probe(blob);
    }
}
