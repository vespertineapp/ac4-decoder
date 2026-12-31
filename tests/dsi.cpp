#include "check.hpp"
#include "movie.hpp"
using namespace test;

TEST(legacy_dsi) {
    for (unsigned envelope : {0,1}) {
        Writer w;
        w.put(3,envelope); w.put(7,0); w.put(1,1); w.put(4,13); w.put(9,1);
        if (envelope) {
            w.put(2,0); w.put(32,0); w.put(32,0); w.put(6,0);
            w.put(8,0); w.put(8,9); w.put(5,31);
        } else { w.put(1,1); w.put(5,0); w.put(5,0); }
        w.put(3,2); w.put(1,1); w.put(5,14); w.put(17,0);
        if (envelope) w.put(24,1);
        w.put(5,1); w.put(2,0); w.put(1,0); w.put(1,0); w.put(2,0);
        auto d = dac4(w.data);
        CHECK(d.version==envelope && d.baseHz==48000 && d.rate==13);
        CHECK(d.presentations.at(0).id==14 && d.presentations.at(0).compatibility==2);
        for (size_t n=0; n<w.data.size(); ++n) rejects([&]{dac4(Bytes(w.data).first(n));});
    }
}
TEST(modern_dsi) {
    Writer w;
    w.put(3,1); w.put(7,2); w.put(1,1); w.put(4,3); w.put(9,2);
    w.put(1,1); w.put(16,76); w.put(1,1);
    for (int i=0;i<4;++i) w.put(32,0);
    w.put(2,0); w.put(32,0); w.put(32,0); w.put(4,0);
    w.put(8,2); w.put(8,255); w.put(16,5);
    for (int i=0;i<260;++i) w.put(8,255);
    Writer p;
    p.put(5,31); p.put(3,2); p.put(1,1); p.put(5,4); p.put(19,0);
    p.put(1,1); p.put(5,12); p.put(3,7); p.put(24,1);
    p.put(1,0); p.put(1,0);
    p.put(3,5); p.put(8,1); p.put(3,0); p.put(24,1);
    p.put(1,0); p.put(2,2); p.put(2,0);
    while (p.count%8) p.put(1,0);
    p.put(7,33); p.put(9,300);
    w.put(8,1); w.put(8,p.data.size());
    for (unsigned v : p.data) w.put(8,v);
    auto d=dac4(w.data);
    CHECK(d.version==1 && d.bitstreamVersion==2 && d.program==76);
    CHECK(!d.presentations.at(0).understood && d.presentations.at(1).id==300);
    CHECK(d.presentations.at(1).channelMode==12 && d.presentations.at(1).channels==1);
    for (size_t i=0;i<w.data.size()*8;++i) {
        auto changed=w.data;
        changed[i/8]^=128>>(i%8);
        try {
            auto test=dac4(changed);
            CHECK(test.presentations.size()<=511);
            for (auto& entry:test.presentations) CHECK(entry.channels<(1u<<24));
        } catch (Error) {}
    }
    CHECK(d.presentations.at(1).preVirtualized && d.presentations.at(1).immersive);
    for (size_t n=0; n<w.data.size(); ++n) rejects([&]{dac4(Bytes(w.data).first(n));});
    w.data[w.data.size()-p.data.size()-1] = 1;
    rejects([&]{dac4(w.data);},Error::truncated);
}
TEST(presentation_matching) {
    Description d;
    d.understood=true; d.id=45;
    Frame f;
    f.presentations.resize(3);
    f.presentations[0].id=67;
    f.presentations[2].id=45;
    CHECK(match(d,f)==2);
    f.presentations[1].id=45;
    CHECK(!match(d,f));
    d.id.reset();
    CHECK(!match(d,f));
    f.presentations.resize(1);
    f.presentations[0].id.reset();
    CHECK(match(d,f)==0);
    f.presentations[0].enabled=false;
    CHECK(!match(d,f));
}
