#include "check.hpp"
#include "targets.hpp"
#include "oamd.hpp"
#include <cmath>
#include <fstream>
#include <random>
using namespace test;
namespace {
template<class F> void disturb(const Data& message,F read) {
    auto probe=[&](Bytes x) {
        try {read(x);} catch (Error) {}
    };
    for (unsigned i=0;i<message.size();++i) rejects([&]{read(Bytes(message).first(i));});
    for (size_t i=0;i<message.size()*8;++i) {
        auto copy=message;
        copy[i/8]^=128>>(i%8);
        probe(copy);
    }
    std::mt19937 gen(1567);
    for (unsigned i=0;i<2000;++i) {
        Data random(gen()%128);
        for (auto& x:random) x=gen();
        probe(random);
    }
}
Writer targets(Data name) {
    Writer w;
    w.put(2,3);w.put(5,name.size());
    for (auto x:name) w.put(8,x);
    w.extended(2,3);
    for (unsigned i=0;i<4;++i) {
        w.put(3,i);w.put(4,8>>i);
        w.put(1,i==3);
        if (i==3) w.put(4,9);
        w.put(1,1);w.put(6,i==2?63:6);
        w.put(1,i<2);
        if (i<2) w.put(5,i?27:3);
        w.put(1,0);w.put(2,2);w.put(1,1);w.extended(1,1+i);
    }
    return w;
}
Writer alternativeObject(bool keep) {
    Writer w;
    w.put(2,1);w.put(6,12);w.put(6,33);w.put(5,16);w.put(3,6);
    w.put(1,1);w.put(2,1);w.put(2,2);
    w.put(1,keep);
    if (!keep) {
        w.put(1,1);w.put(1,1);w.put(6,21);
        w.put(1,1);w.put(6,31);w.put(6,30);w.put(5,10);
    }
    w.put(1,!keep);
    if (!keep) {
        w.variable(2,1);
        w.put(4,15);w.put(2,0);w.put(2,3);w.put(2,1);w.put(6,0);
    }
    w.put(1,0);w.put(1,0);w.put(1,1);w.put(6,63);w.put(2,0);
    return w;
}
}
TEST(target_categories_and_labels) {
    auto encoded=targets({'A',0});
    auto parse=[&](Bytes input) {
        TargetReader reader;
        detail::Bits b(input);
        return reader.read(b,3);
    };
    const auto plan=parse(encoded.data);
    CHECK(plan.name==Data{'A'} && plan.targets.size()==4);
    for (unsigned i=0;i<4;++i) {
        auto& item=plan.targets.at(plan.select(Device(i)));
        CHECK(item.level==i && item.streams.size()==3 && !item.streams.front().active);
        CHECK(item.streams[1].active && !item.streams[1].index);
        CHECK(item.streams[2].index==1+i && item.duckDb);
        CHECK(*item.duckDb==(i==2?-INFINITY:-6.));
        CHECK(plan.gain(Device(i))==(i==0?2.:i==3?1.:.5));
    }
    TargetReader reader;
    auto first=targets({'A','B'}),last=targets({'C',0,2});
    detail::Bits a(first.data),b(last.data);
    CHECK(reader.read(a,3).name.empty());
    CHECK(reader.read(b,3).name==Data({'A','B','C'}));
    disturb(encoded.data,parse);
}
TEST(alternative_position_gain_precision_and_keep) {
    std::ifstream f(".build/oamd",std::ios::binary);
    OamdTables table(Data(std::istreambuf_iterator<char>(f),{}));
    ObjectTrack track;
    track.anchor=Anchor::Dynamic;
    ObjectTime time{};
    auto read=[&](OamdReader& reader,Bytes bytes,unsigned index,bool active=true) {
        detail::Bits b(bytes);
        auto result=reader.single(table,b,{&track,1},{&time,1},true,{},ObjectChoice{active,index});
        CHECK(result.endBit<=bytes.size()*8);
        return result.blocks.at(0).objects.at(0);
    };
    auto data=alternativeObject(false).data;
    OamdReader reader;
    auto original=read(reader,data,0);
    CHECK(original.x==12./62 && original.gainDb==0);
    for (bool keep:{false,true}) {
        auto item=read(reader,alternativeObject(keep).data,1);
        CHECK(item.noDucking && item.category==1 && item.gainDb==-7);
        CHECK(std::abs(item.x-31.2/62)<1e-12 && std::abs(item.y-29.6/62)<1e-12);
        CHECK(std::abs(item.z+9.6/15)<1e-12);
    }
    CHECK(read(reader,data,2).gainDb==-INFINITY);
    CHECK(!read(reader,data,0,false).active);
    rejects([&]{read(reader,data,3);});
    disturb(data,[&](Bytes bytes){OamdReader fresh;read(fresh,bytes,1);});
}
