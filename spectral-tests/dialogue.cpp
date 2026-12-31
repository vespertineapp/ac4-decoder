#include <bit>
#include "playback.hpp"
#include "check.hpp"
#include "dialogue.hpp"
#include <fstream>
#include <cmath>
using namespace test;
using detail::Bits;
namespace {
void symbol(Writer& w,const Data& tables,unsigned book,unsigned index) {
    Bits b(tables);b.skip(40*b.get(16));
    for (unsigned i=0;i<book;++i) b.skip(40*b.get(16));
    CHECK(index<b.get(16));
    b.skip(index*40);
    auto width=b.get(8);
    w.put(width,b.get(32));
}
}
TEST(dialogue_modes) {
    std::ifstream f(".build/metadata",std::ios::binary);
    Data books(std::istreambuf_iterator<char>(f),{});
    ToolTables tables(books);
    unsigned cases=0;
    for (unsigned method=0;method<4;++method) for(unsigned mask=0;mask<8;++mask) for(bool mid:{false,true}) {
        unsigned n=unsigned(std::popcount(mask));
        bool cross=method&1,wave=method>=2;
        if (mid && (cross || n!=2)) continue;
        Writer w; w.put(1,1);w.put(2,method);w.put(2,1);w.put(3,mask);
        if (n) {
            if (cross) for (unsigned i=1;i<n;++i) w.put(5,0);
            if (!cross && n==2) w.put(1,mid);
            for (unsigned i=0;i<8*(n-mid);++i) {
                if (!i) symbol(w,books,cross,cross?25:5);
                else symbol(w,books,2+cross,cross?60:31);
            }
            if (wave) w.put(5,31);
        }
        auto parse=[&](Bytes raw) {
            DialogueReader reader;
            Bits b(raw);
            auto d=reader.read(b,tables,4,true);
            return std::pair{d,b.position()};
        };
        auto [control,len]=parse(w.data);
        CHECK(len==w.count);
        std::vector<QmfFrame> samples(6),isolated(3);
        for (unsigned i=0;i<6;++i) for (auto& row:samples[i]) row.fill(1.+i);
        for (unsigned i=0;i<3;++i) for (auto& row:isolated[i]) row.fill(10.+i);
        DialogueSynthesis synth;
        synth.apply(control,samples,8,9.,isolated);
        double sum=0;
        unsigned last=0;
        for (unsigned i=0;i<3;++i) if (mask&(4>>i)) {sum+=1+i;last=i;}
        for (unsigned c=0;c<6;++c) for (unsigned t=0;t<8;++t) for (unsigned k=0;k<64;++k) {
            double add=0;
            if (c<3 && (mask&(4>>c)) && k<=40) {
                if (cross) add=c!=last?0.:wave?10:-.5*sum;
                else if (mid) add=wave?5.:.25*sum;
                else add=wave?10.+c:.5*(1.+c);
            }
            double expected=1+c+add*(std::pow(10.,.3)-1)*(t+.5)/8;
            CHECK(std::abs(samples[c][t][k]-expected)<1e-10);
        }
        for (unsigned i=0;i<w.data.size();++i) rejects([&]{parse(Bytes(w.data).first(i));});
        auto probe=[&](Data x) {
            try {CHECK(parse(x).second<=x.size()*8);} catch (Error) {}
        };
        for (unsigned i=0;i<w.count;++i) {
            auto x=w.data;x[i/8]^=128>>(i%8);probe(x);
        }
        unsigned seed=method+mask;
        for (unsigned i=0;i<100;++i) {
            Data x(i%60);
            for (auto& b:x) b=(seed=seed*1664525u+1013904223u)>>24;
            probe(x);
        }
        ++cases;
    }
    CHECK(cases==38);
}
TEST(dialogue_channel_change) {
    std::ifstream f(".build/metadata",std::ios::binary);
    Data books(std::istreambuf_iterator<char>(f),{});
    ToolTables tables(books);
    DialogueReader reader;
    Writer stereo;
    stereo.put(1,1);stereo.put(4,0);stereo.put(3,6);stereo.put(1,0);
    symbol(stereo,books,0,3);
    for (unsigned i=1;i<16;++i) symbol(stereo,books,2,i==8?35:31);
    Bits first(stereo.data);
    reader.read(first,tables,1,true);
    Writer right;
    right.put(2,3);right.put(4,0);right.put(3,2);right.put(1,0);
    for (unsigned i=0;i<8;++i) symbol(right,books,2,31);
    Bits second(right.data);
    auto d=reader.read(second,tables,1,false);
    CHECK(d.route[0]==1 && d.param[0][0]==.7);
}

TEST(simulcast_reader_and_large_layout) {
    std::ifstream f(".build/metadata",std::ios::binary);
    Data pack(std::istreambuf_iterator<char>(f),{});
    ToolTables books(pack);
    Writer s;
    s.put(1,1); s.put(2,0); s.put(2,1); s.put(3,1);
    auto fields=[&](unsigned level) {
        symbol(s,pack,0,level);
        for (unsigned i=1;i<8;++i) symbol(s,pack,2,31);
    };
    fields(10);
    const auto primary=s.count;
    s.put(1,1); fields(5);
    auto parse=[&](Bytes data,bool reduced) {
        DialogueReader reader;
        Bits b(data);
        return reader.read(b,books,14,true,reduced);
    };
    for (bool reduced:{false,true}) {
        auto control=parse(s.data,reduced);
        CHECK(control.count==1 && control.param[0][0]==(reduced?.5:1.));
        for (unsigned i=0;i<s.data.size();++i) rejects([&]{parse(Bytes(s.data).first(i),reduced);});
        unsigned seed=89;
        for (unsigned i=0;i<s.count+1500;++i) {
            auto d=s.data;
            if (i<s.count) d[i/8]^=128>>(i%8);
            else for (auto& v:d) {seed=seed*1664525+1013904223;v=seed>>24;}
            try {CHECK(parse(d,reduced).count<=3);} catch (Error) {}
        }
    }
    Writer stream,info;
    stream.put(4,0); stream.put(7,primary); stream.put(1,0);
    for (unsigned j=0;j<primary;++j) stream.put(1,1&(s.data[j/8]>>(7-j%8)));
    stream.put(1,0);
    info.put(1,0); info.put(7,96); info.put(1,0); info.put(5,1); info.put(22,0);
    Group g;
    g.audio.emplace_back().channelMode=15;
    g.audio[0].version=1;
    Presentation p;
    p.independent=true; p.groups.push_back(0);
    PlaybackOptions o;
    o.enhancement=9;
    Playback decoder(pack,o);
    std::vector<QmfFrame> q(24);
    for (auto& v:q) for (auto& slot:v) slot.fill(1.);
    decoder.submit(stream.data,info.data,p,g,8,true,true);
    decoder.apply(q,8,0,48000,15,false);
    for (unsigned c=0;c<q.size();++c) {
        double x=c==4?1+(std::pow(10.,.3)-1)*.9375:1;
        CHECK(std::abs(q[c][7][0]-x)<1e-10 && q[c][7][61].real()==1);
    }
}
