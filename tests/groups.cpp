#include "check.hpp"
using namespace test;

namespace {
void mode(Writer& w, unsigned m) {
    constexpr unsigned code[] = {0,2,12,13,14,120,121,122,123,124,125,252,253,508,509,510};
    constexpr unsigned bits[] = {1,2,4,4,4,7,7,7,7,7,7,8,8,9,9,9};
    w.put(bits[m],code[m]);
    if (m >= 11 && m <= 14) w.put(4,13);
}
void simple(Writer& w, unsigned index, unsigned version = 1) {
    w.put(1,1);
    for (unsigned i=0; i<version; ++i) w.put(1,1);
    w.put(1,0); w.put(3,3); w.put(1,0);
    w.put(10,0); // emdf and both reserved lengths
    w.put(1,0); w.extended(3,index);
    w.put(2,0); w.put(2,1); w.extended(2,1);
}
void group(Writer& w, unsigned m, unsigned index = 0) {
    w.put(4,0b1011);
    mode(w,m);
    w.put(2,0);
    if (m>=7 && m<=10) w.put(1,1);
    w.put(1,1); w.extended(2,index); w.put(1,0);
}
}
TEST(legacy_channels) {
    for (unsigned v : {0,1}) for (unsigned m=0; m<=10; ++m) {
        Writer w;
        w.prefix(v,13,1,1);
        w.put(1,1); w.put(1,0); w.put(3,7); w.put(1,1); w.variable(2,45);
        w.put(10,0);
        mode(w,m);
        w.put(2,0b10); w.put(1,1); w.put(5,0b01101);
        if (m>=7) w.put(1,1);
        w.put(1,1); w.put(3,2); w.put(2,2); w.put(6,2); w.put(16,0x656e);
        w.put(1,1); w.put(2,0); w.put(2,0);
        auto f = parse(w.finish());
        CHECK(f.presentations.size()==1 && f.presentations.at(0).id==45);
        const Group& g = f.groups.at(f.presentations.at(0).groups.at(0));
        CHECK(g.classifier==2 && g.language==Data({'e','n'}));
        const auto& a=g.audio.at(0);
        CHECK(a.index==0 && a.channelMode==m && a.bitrateIndex==9);
        CHECK(a.sampleMultiplier==2 && a.ndot==1 && a.additionalBase==(m>=7));
    }
}
TEST(legacy_hsf_emdf) {
    Writer w;
    w.prefix(0,2,2,1);
    w.put(1,0); w.put(3,5); w.put(1,0); w.put(3,7); w.put(1,0);
    w.put(2,3); // factor 4
    w.put(2,0); w.extended(3,9,3); w.put(1,1); w.extended(2,5);
    w.put(4,6); w.put(8,0); w.put(32,0); // 1+4 bytes
    w.put(1,1); mode(w,1); w.put(3,0); w.put(4,9); w.put(2,0);
    w.extended(2,4); w.put(2,1); w.put(2,1); w.put(10,0);
    auto f=parse(w.finish({1,1,1,1,1,1}));
    CHECK(f.presentations.at(0).factor==4 && f.presentations.at(0).emdf.at(0)==5);
    const auto& a=f.groups.at(0).audio.at(0);
    CHECK(a.hsfIndex==4 && a.ndot==9);
}
TEST(immersive_groups) {
    for (unsigned m=0; m<16; ++m) {
        Writer w;
        w.prefix(2,13,5,2);
        w.put(1,1); w.put(16,0xabcd); w.put(1,1);
        for (unsigned i=0;i<16;++i) w.put(8,i);
        simple(w,1); simple(w,0,2);
        group(w,1); group(w,m,2);
        auto bytes=w.finish({4,3,2});
        auto f=parse(bytes);
        CHECK(f.uuid.size()==16 && f.uuid.at(15)==15 && f.program==0xabcd);
        CHECK(f.presentations.at(0).groups.at(0)==1 && f.presentations.at(1).version==2);
        CHECK(f.presentations.at(0).metadata==1 && f.groups.at(0).audio.at(0).channelMode==1);
        auto a=f.groups.at(1).audio.at(0);
        CHECK(a.channelMode==m && a.index==2 && a.version==1);
        if (m>=11 && m<=14) CHECK(a.presence==13);
        for (unsigned i=0;i<bytes.size();++i) rejects([&]{parse(Bytes(bytes).first(i));});
    }
}
TEST(fractions_and_shared_groups) {
    Writer w;
    w.prefix(2,11,0,2); w.put(1,0);
    for (int i=0;i<2;++i) {
        w.put(1,0); w.put(3,1); w.put(2,2); w.put(3,3); w.put(1,0);
        w.put(2,3); w.put(10,0); w.put(2,3); w.put(1,1);
        w.put(3,0); w.put(3,1); w.put(2,2); w.put(2,3); w.extended(2,2+i);
    }
    group(w,1);
    w.put(4,0b0011); mode(w,0); w.put(2,0); w.put(1,1); w.put(1,0);
    auto f=parse(w.finish({5,0,2,2}));
    CHECK(f.groups.size()==2 && !f.groups.at(1).present);
    CHECK(f.presentations.at(1).groups.size()==2 && f.presentations.at(1).fraction==4);
    CHECK(f.presentations.at(0).multiPID && f.presentations.at(0).preVirtualized);
    CHECK(!f.groups.at(1).audio.at(0).index && f.presentations.at(1).metadata==3);
}
TEST(ajoc_and_objects) {
    for (unsigned fixed : {0,1}) {
        Writer w;
        w.prefix(2,13,1,1); w.put(1,0); simple(w,0);
        w.put(3,0b100); w.put(2,0); w.put(1,0); // two LF, object group
        w.put(2,3); w.put(2,2); // OAMD
        w.put(1,1); w.put(1,1); w.put(1,fixed);
        if (!fixed) { w.put(4,2); w.put(1,1); }
        w.put(1,1); w.put(3,5); w.put(1,0); w.put(8,0); // common and 1 additional byte
        w.extended(4,16,3); w.put(1,1);
        w.put(2,0); w.put(1,1); w.put(2,0);
        w.put(1,0); w.put(3,4); w.put(2,3);
        w.put(2,0); w.put(1,1); w.extended(2,3);
        w.put(1,1); w.put(3,0); w.put(2,3); w.put(1,1); w.put(16,0x6573);
        auto f=parse(w.finish({30,1,7,11}));
        auto& g=f.groups.at(0);
        CHECK(g.oamd==2 && g.serialized && g.startsTag && g.language==Data({'e','s'}));
        auto a=g.audio.at(0);
        CHECK(a.kind==Kind::ajoc && a.lfe && a.staticDownmix==bool(fixed));
        CHECK(a.downmix==(fixed?5:3) && a.upmix==17);
        auto d=g.audio.at(1);
        CHECK(d.kind==Kind::object && d.index==3 && d.objects==6 && d.lfe);
    }
}
TEST(reference_validation) {
    Writer w;
    w.prefix(2,13,0,1); w.put(1,0); simple(w,0); group(w,1,4);
    rejects([&]{parse(w.finish({2,1}));},Error::malformed);
    Writer z;
    z.prefix(2,13,0,1); z.put(1,0); simple(z,100000);
    rejects([&]{parse(z.finish());},Error::limit);
}
TEST(embedded_v1) {
    Writer inner;
    inner.put(1,1); inner.put(1,0); inner.put(10,0); inner.put(1,0);
    inner.put(4,0b1011); inner.put(1,1); mode(inner,1);
    inner.put(2,0); inner.put(1,1); inner.put(2,0); inner.put(1,0);
    inner.put(2,0); inner.put(2,1); inner.put(2,1);
    for (bool bad : {false,true}) {
        Writer w;
        w.prefix(1,13,0,1);
        w.put(1,0); w.extended(3,7); w.put(2,2); w.put(3,3);
        w.put(1,0); w.put(10,0); w.put(1,0);
        w.put(5,bad ? 1 : inner.data.size()); w.put(1,0);
        for (auto c : inner.data) w.put(8,c);
        w.put(2,0);
        auto bytes=w.finish({5,1});
        if (bad) rejects([&]{ parse(bytes); },Error::truncated);
        else {
            auto f=parse(bytes);
            CHECK(f.presentations.at(0).version==1 && f.presentations.at(0).metadata==1);
            CHECK(f.groups.at(0).audio.at(0).version==1);
        }
    }
}
TEST(direct_object_codebook) {
    for (unsigned id=0; id<8; ++id) {
        for (bool dynamic : {false,true}) {
            Writer w;
            w.prefix(2,13,0,1); w.put(1,0); simple(w,0);
            w.put(4,0b1010); w.put(2,0); w.put(3,id);
            if (dynamic) w.put(2,3);
            else { w.put(4,7); w.put(3,2); } // 5.1 static bed
            w.put(2,0); w.put(1,1); w.put(2,0); w.put(1,0);
            auto data=w.finish({4,1});
            if (id>4) rejects([&]{parse(data);},Error::malformed);
            else {
                constexpr unsigned withLFE[]={1,2,3,4,6};
                auto a=parse(data).groups.at(0).audio.at(0);
                CHECK(a.lfe && a.objects==withLFE[id]);
            }
        }
    }
}
TEST(object_assignments) {
    for (unsigned code=0;code<8;++code) {
        Writer w;
        w.prefix(2,13,1,1);w.put(1,0);simple(w,0);
        w.put(4,10);w.put(2,1);w.put(2,3);w.put(1,0);
        w.put(4,12);w.put(3,1);w.put(3,code);
        w.put(2,0);w.put(1,1);w.put(2,0);w.put(1,0);
        auto frame=w.finish({5,1});
        auto run=[](Bytes data) {
            auto f=parse(data);
            CHECK(!f.groups.empty());
            return objectLayout(f.groups.at(0));
        };
        auto layout=run(frame);
        CHECK(layout.size()==14 && layout[0].anchor==Anchor::Lfe);
        CHECK(layout[1].anchor==Anchor::Left && layout[2].anchor==Anchor::Right);
        if (code) CHECK(layout[3].anchor==Anchor::Center);
        if (code>=2) CHECK(layout[4].anchor==Anchor::SideLeft);
        if (code>=5) CHECK(layout[6].anchor==Anchor::BackLeft);
        CHECK(layout.back().anchor==Anchor::Dynamic);
        for(unsigned n=0;n<frame.size();++n) rejects([&]{run(Bytes(frame).first(n));});
        auto probe=[](Bytes d) {
            try {
                for (auto& group:parse(d).groups) if (!group.audio.empty() && group.audio[0].kind!=Kind::channel)
                    CHECK(objectLayout(group).size()<=128);
            } catch (Error) {}
        };
        for (unsigned i=0;i<frame.size()*8;++i) {
            auto x=frame;x[i/8]^=128>>(i%8);probe(x);
        }
        unsigned seed=code;
        for (unsigned i=0;i<250;++i) {
            Data x(i%96);
            for (auto& b:x) b=(seed=seed*1664525u+1013904223u)>>24;
            probe(x);
        }
    }
}
TEST(direct_split_beds) {
    Writer w;
    w.prefix(2,13,0,1);w.put(1,0);simple(w,0);
    w.put(3,4);w.put(2,0);w.put(3,0);
    w.put(3,4);w.put(4,7);w.put(3,5);
    w.put(2,0);w.put(1,1);w.put(2,0);
    w.put(1,0);w.put(3,2);w.put(3,2);
    w.put(2,0);w.put(1,1);w.put(2,2);w.put(1,0);
    auto f=parse(w.finish({1,1,1}));
    auto v=objectLayout(f.groups.at(0));
    CHECK(v.size()==8);
    CHECK(v.at(3).anchor==Anchor::Lfe && v.at(3).signal==0);
    CHECK(v.at(0).signal==1 && v.at(5).signal==5);
    CHECK(v.at(6).anchor==Anchor::BackLeft && v.at(6).element==1 && v.at(6).signal==0);
    f.groups[0].audio[1].objects=3;
    rejects([&]{objectLayout(f.groups.at(0));});
}
