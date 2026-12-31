#include "check.hpp"
#include "asf.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
using namespace test;

namespace {
const Data& books() {
    static const Data bytes=[] {
        std::ifstream in(".build/books",std::ios::binary);
        CHECK(bool(in));
        return Data(std::istreambuf_iterator<char>(in),{});
    }();
    return bytes;
}
void symbol(Writer& w,unsigned cb,unsigned id) {
    constexpr unsigned counts[]={121,81,81,81,81,81,81,64,64,169,169,289,22};
    CHECK(cb<13 && id<counts[cb]);
    for (unsigned i=0;i<cb;++i) id+=counts[i];
    const auto& b=books();
    auto pos=id*5;
    unsigned len=b.at(pos), value=0;
    for (unsigned i=1;i<=4;++i) value=value*256+b.at(pos+i);
    w.put(len,value);
}
void prefix(Writer& w,unsigned bands,bool stereo=false) {
    w.put(stereo?3:1,0);
    for (int i=0;i<(stereo?2:1);++i) {
        w.put(1,0); w.put(1,1); w.put(6,bands);
    }
}
void band(Writer& w,unsigned cb) { w.put(4,cb); w.put(5,0); }
void single(Writer& w,bool negative) {
    band(w,1);
    symbol(w,1,negative ? 13 : 67);
    w.put(8,140); w.put(1,0);
}
void stream(bool stereo) {
    Data out;
    for (unsigned seq=0;seq<3;++seq) {
        Writer audio;
        prefix(audio,1,stereo);
        single(audio,false);
        if (stereo) single(audio,true);
        Writer sub;
        sub.put(15,audio.data.size()); sub.put(1,0);
        for (auto byte:audio.data) sub.put(8,byte);
        sub.put(7,96); sub.put(1,0); sub.put(2,0);
        sub.put(7,2); sub.put(1,0); sub.put(3,0);
        Writer toc;
        toc.prefix(0,13,seq,1);
        toc.put(1,1); toc.put(1,0); toc.put(3,0); toc.put(1,0); toc.put(10,0);
        toc.put(stereo?2:1,stereo?2:0); toc.put(3,0); toc.put(1,1); toc.put(2,0);
        toc.put(2,0); toc.put(2,1); toc.put(1,1); toc.put(1,0); toc.put(10,sub.data.size());
        Writer sync;
        sync.put(16,0xac40); sync.put(16,toc.data.size()+sub.data.size());
        for (const Data* d : {&sync.data,&toc.data,&sub.data}) out.insert(out.end(),d->begin(),d->end());
    }
    std::ofstream file(stereo?".build/stereo.ac4":".build/mono.ac4",std::ios::binary);
    file.write(reinterpret_cast<const char*>(out.data()),std::streamsize(out.size()));
    CHECK(bool(file));
}
}
TEST(books_and_tuples) {
    MusicAsf decoder(books());
    constexpr unsigned first[]={0,67,67,27,27,49,49,8,8,13,13,17};
    for (unsigned cb=1;cb<=11;++cb) {
        Writer w; prefix(w,1); band(w,cb);
        symbol(w,cb,first[cb]);
        const bool signs=cb==3 || cb==4 || cb>=7;
        if (signs) w.put(1,1);
        if (cb>=5) symbol(w,cb,cb<7?40:0);
        w.put(8,104); w.put(1,0);
        auto s=decoder.decode(w.data,1,0);
        CHECK(s.channels==1 && s.lines[0][0]==(signs?-2:2));
        for (unsigned i=1;i<2048;++i) CHECK(s.lines[0][i]==0);
        for (size_t i=0;i<w.data.size();++i) rejects([&]{decoder.decode(Bytes(w.data).first(i),1,0);});
    }
}
TEST(escaped_magnitudes_and_deltas) {
    MusicAsf decoder(books());
    Writer w; prefix(w,2); band(w,11); band(w,1);
    symbol(w,11,288); w.put(2,2);
    w.put(1,0); w.put(4,11); // -27
    w.put(2,2); w.put(5,0); // +32
    symbol(w,11,0); symbol(w,1,67);
    w.put(8,100); symbol(w,0,64); w.put(1,0);
    auto s=decoder.decode(w.data,1,0);
    CHECK(std::abs(s.lines[0][0]+81)<1e-11 && s.lines[0][4]==2);
    CHECK(std::abs(s.lines[0][1]-std::pow(32.,4./3))<1e-10);
}
TEST(noise_and_zero_sections) {
    MusicAsf decoder(books());
    Writer w; prefix(w,3); band(w,0); band(w,1); band(w,0);
    symbol(w,1,67); w.put(8,104); w.put(1,1);
    symbol(w,12,17); symbol(w,12,0);
    auto s=decoder.decode(w.data,1,0);
    CHECK(std::abs(s.lines[0][0]-1.613121)<1e-6);
    CHECK(std::abs(s.lines[0][1]-0.326881)<1e-6);
    CHECK(s.lines[0][4]==2 && s.lines[0][8]==0);
    CHECK(s.lines[0]==decoder.decode(w.data,1,256).lines[0]);
    CHECK(s.lines[0]!=decoder.decode(w.data,1,1).lines[0]);
    Writer z; prefix(z,63); z.put(4,0); z.put(5,31); z.put(5,31); z.put(5,0);
    z.put(8,0); z.put(1,0);
    CHECK(decoder.decode(z.data,1,0).lines[0]==Spectrum{});
}
TEST(simple_stereo) {
    MusicAsf decoder(books());
    Writer w; prefix(w,1,true); single(w,false); single(w,true);
    auto s=decoder.decode(w.data,2,0);
    CHECK(s.channels==2 && s.lines[0][0]==1024 && s.lines[1][0]==-1024);
    stream(false); stream(true);
}
TEST(spectral_errors) {
    MusicAsf decoder(books());
    rejects([&]{MusicAsf bad(Bytes(books()).first(40));});
    Data damaged=books();
    damaged[0]=0;
    rejects([&]{MusicAsf bad(damaged);});
    rejects([&]{decoder.decode(Data{0},1,0);},Error::truncated);
    rejects([&]{decoder.decode(Data{255},2,0);},Error::unsupported);
    rejects([&]{decoder.decode(Data{0},3,0);},Error::unsupported);
    Writer invalid; prefix(invalid,1); band(invalid,12);
    rejects([&]{decoder.decode(invalid.data,1,0);},Error::malformed);
    Writer length; prefix(length,1); length.put(4,1); length.put(5,1);
    rejects([&]{decoder.decode(length.data,1,0);},Error::malformed);
    Writer overflow; prefix(overflow,1); band(overflow,11); symbol(overflow,11,272);
    overflow.put(1,0); overflow.put(9,511);
    rejects([&]{decoder.decode(overflow.data,1,0);},Error::malformed);
    unsigned seed=0xb34;
    for (int i=0;i<2000;++i) {
        Data data(32);
        for (auto& byte : data) { seed=seed*1664525u+1013904223u; byte=seed>>24; }
        data[0]=(data[0]&31)|32;
        try {
            auto s=decoder.decode(data,1,0);
            for (double x : s.lines[0]) CHECK(std::isfinite(x));
        } catch (Error) {}
    }
}
TEST(shared_stereo_parameters) {
    MusicAsf decoder(books());
    for (unsigned mode : {0,1,2,3}) {
        for (bool all : {false,true}) {
            Writer w;
            w.put(2,0); w.put(1,1); w.put(1,1); w.put(6,3); w.put(2,mode);
            if (mode==1) w.put(3,5);
            if (mode==3) {
                w.put(1,all);
                if (!all) w.put(2,2);
                symbol(w,0,65);
                if (all) symbol(w,0,55);
            }
            for (unsigned c=0;c<2;++c) {
                w.put(4,1); w.put(5,2);
                for (int i=0;i<3;++i) symbol(w,1,67);
                w.put(8,c?100:104); symbol(w,0,60); symbol(w,0,60); w.put(1,0);
            }
            auto r=decoder.decode(w.data,2,0);
            for (unsigned i=0;i<3;++i) {
                const bool direct=mode==0 || (mode==1 && i==1) || (mode==3 && i==2 && !all);
                const bool sap=mode==3 && i<2;
                CHECK(r.lines[0][4*i]==(direct ? 2 : sap ? 4 : 3));
                CHECK(r.lines[1][4*i]==(sap ? 0 : 1));
            }
        }
    }
}
TEST(mixed_transform_lengths) {
    MusicAsf decoder(books());
    for (unsigned first=0;first<4;++first) for (unsigned last=0;last<4;++last) {
        const auto n0=8u>>first, n1=8u>>last;
        Writer w;
        w.put(3,0); w.put(2,first); w.put(2,last);
        w.put(std::min(6u,4+first),2);
        if (first!=last) w.put(std::min(6u,4+last),2);
        unsigned groups=first==last ? 1 : 2;
        for (unsigned i=0;i<n0+n1-groups;++i) w.put(1,1);
        w.put(4,1); w.put(first==3?5:3,1);
        if (groups==2) { w.put(4,1); w.put(last==3?5:3,1); }
        for (unsigned g=0;g<groups;++g) for (unsigned band=0;band<2;++band)
            for (unsigned j=0;j<(groups==1?n0+n1:g?n1:n0);++j)
                symbol(w,1,band?13:67);
        w.put(8,100);
        for (unsigned i=1;i<groups*2;++i) symbol(w,0,64);
        w.put(1,0);
        auto r=decoder.decode(w.data,1,0);
        CHECK(r.windows[0].size()==n0+n1);
        unsigned pos=0;
        for (unsigned i=0;i<n0+n1;++i) {
            auto length=128u<<(i<n0?first:last);
            CHECK(r.windows[0].at(i)==length);
            const double gain=(i<n0 || first==last)?1:4;
            CHECK(r.lines[0][pos]==gain && r.lines[0][pos+4]==-2*gain);
            for (unsigned j=8;j<length;++j) CHECK(r.lines[0][pos+j]==0);
            pos+=length;
        }
        CHECK(pos==2048);
    }
}
TEST(group_prediction) {
    MusicAsf decoder(books());
    Writer w;
    w.put(2,0); w.put(1,1); w.put(1,0); w.put(4,15);
    w.put(6,1); w.put(1,0); // two 1024 windows, separate groups
    w.put(2,3); w.put(1,1); w.put(1,1); // time prediction
    symbol(w,0,65); symbol(w,0,55);
    for (unsigned c=0;c<2;++c) {
        band(w,1); band(w,1);
        symbol(w,1,67); symbol(w,1,67);
        w.put(8,100); symbol(w,0,60); w.put(1,0);
    }
    auto r=decoder.decode(w.data,2,0);
    CHECK(r.lines[0][0]==2.5 && r.lines[1][0]==-0.5);
    CHECK(r.lines[0][1024]==2 && r.lines[1][1024]==0);
}

TEST(base_length_damage) {
    MusicAsf d(books());
    for (unsigned n : {384,512,768,960,1024,1536,1920,2048}) {
        Writer w;
        w.put(2,0);
        if (n>=1536) w.put(1,1);
        else w.put(2,n<=512?2:3);
        w.put(6,1); w.put(4,1); w.put(n<=512?3:5,0);
        symbol(w,1,67); w.put(8,100); w.put(1,0);
        auto decode=[&](Bytes bytes) {
            auto r=d.decode(bytes,1,0,n);
            unsigned total=0;
            for (auto len:r.windows[0]) total+=len;
            CHECK(total==n);
            for (auto x:r.lines[0]) CHECK(std::isfinite(x));
            return r.lines[0][0];
        };
        CHECK(decode(w.data)==1);
        for (unsigned i=0;i<w.data.size();++i)
            rejects([&]{decode(Bytes(w.data).first(i));});
        for (unsigned i=0;i<w.count;++i) {
            auto altered=w.data;
            altered[i/8]^=128>>(i%8);
            try { decode(altered); } catch (Error) {}
        }
        unsigned state=54321+n;
        for (unsigned i=0;i<256;++i) {
            Data bytes(i%96);
            for (auto& x:bytes) { state=22695477u*state+1; x=state>>24; }
            if (!bytes.empty()) bytes[0]&=63;
            try { decode(bytes); } catch (Error) {}
        }
    }
    for (unsigned bad : {0,96,480,1921,8192}) rejects([&]{d.decode(Data{0,0,0},1,0,bad);});
    for (unsigned n : {384,512}) rejects([&]{d.decode(Data{0x30,0,0},1,0,n);},Error::malformed);
}

TEST(band_pack_damage) {
    Data bytes=books();
    for (size_t i=7944;i<bytes.size();++i)
        rejects([&]{MusicAsf d(Bytes(bytes).first(i));});
    CHECK(bytes.size()>7944);
    for (unsigned i=0;i<24;++i) {
        Data changed=bytes;
        changed[7944+i/8]^=1u<<(i%8);
        rejects([&]{MusicAsf d(changed);});
    }
}

TEST(full_noise_sequence_and_high_band_damage) {
    MusicAsf d(books());
    for (unsigned scale : {1,2,4}) for (unsigned seq : {0,1,255,256,1020}) {
        const std::string name=".build/noise-"+std::to_string(scale)+"-"+std::to_string(seq);
        auto read=[&](const char* suffix) {
            std::ifstream f(name+suffix,std::ios::binary);
            CHECK(bool(f));
            return Data(std::istreambuf_iterator<char>(f),{});
        };
        const auto lo=read(".base"), hi=read(".high");
        auto decode=[&](Bytes h) {return d.decode(lo,1,seq,2048,scale,h);};
        const auto result=decode(hi);
        CHECK(result.windows[0].size()==1 && result.windows[0][0]==2048*scale);
        std::ifstream ref(name+".lines",std::ios::binary);
        for (unsigned i=0;i<2048*scale;++i) {
            double expected{};
            CHECK(bool(ref.read(reinterpret_cast<char*>(&expected),sizeof(expected))));
            CHECK(std::abs(result.lines[0][i]-expected)<1e-10);
        }
        if (scale==1) continue;
        for (unsigned i=0;i<hi.size();++i) rejects([&]{decode(Bytes(hi).first(i));});
        auto probe=[&](Bytes data) {
            try {
                auto out=decode(data);
                for (auto x:out.lines[0]) CHECK(std::isfinite(x));
            } catch (Error) {}
        };
        for (unsigned i=0;i<hi.size()*8;++i) {
            Data changed=hi;
            changed[i/8]^=1<<(i%8);
            probe(changed);
        }
        unsigned seed=seq+scale;
        for (unsigned i=0;i<128;++i) {
            Data bytes(i%64);
            for (auto& b:bytes) { seed=seed*1103515245u+12345; b=seed>>16; }
            probe(bytes);
        }
    }
}

TEST(high_switched_groups) {
    MusicAsf d(books());
    Writer lo,hi;
    lo.put(3,0); lo.put(2,0); lo.put(2,1);
    lo.put(4,14); lo.put(5,20); lo.put(10,1023);
    hi.put(6,1); hi.put(6,2);
    for (unsigned n : {15,22}) {
        lo.put(4,1);
        for (--n;n>=7;n-=7) lo.put(3,7);
        lo.put(3,n);
    }
    for (unsigned j=0;j<512;++j) symbol(lo,1,40);
    lo.put(8,100); lo.put(1,0);
    for (unsigned j=0;j<96;++j) symbol(hi,1,j%4==0 ? 67 : 40);
    symbol(hi,0,64); symbol(hi,0,64);
    auto s=d.decode(lo.data,1,0,2048,2,hi.data);
    CHECK(s.windows[0].size()==12);
    for (unsigned i=0;i<8;++i) CHECK(s.lines[0][i*256+128]==1);
    for (unsigned i=0;i<4;++i) {
        CHECK(s.lines[0][2048+i*512+256]==2);
        CHECK(s.lines[0][2048+i*512+288]==4);
    }
}

TEST(speech_spectral_lines) {
    MusicAsf decoder(books());
    std::ifstream file(".build/speech-cases",std::ios::binary);
    CHECK(bool(file));
    uint16_t total{};
    CHECK(bool(file.read(reinterpret_cast<char*>(&total),sizeof(total))));
    unsigned cases=0;
    double peak=0;
    while (file.peek()!=EOF) {
        uint16_t base,n,bits;
        auto read=[&](auto& v){CHECK(bool(file.read(reinterpret_cast<char*>(&v),sizeof(v))));};
        read(base); read(n); read(bits);
        Data bytes((bits+7)/8);
        CHECK(bool(file.read(reinterpret_cast<char*>(bytes.data()),bytes.size())));
        auto out=decoder.decode(bytes,1,0,base);
        CHECK(out.windows[0]==std::vector<unsigned>(base/n,n));
        for (unsigned i=0;i<base;++i) {
            double expected;
            read(expected);
            peak=std::max(peak,std::abs(expected-out.lines[0][i]));
            if (std::abs(expected-out.lines[0][i])>=1e-8)
                std::printf("example %u, line %u, expected %.12g got %.12g\n",cases,i,expected,out.lines[0][i]);
            CHECK(std::abs(expected-out.lines[0][i])<1e-8);
        }
        auto probe=[&](Bytes data) {
            try {
                auto r=decoder.decode(data,1,0,base);
                for (auto x:r.lines[0]) CHECK(std::isfinite(x));
            } catch (Error) {}
        };
        for (size_t i=0;i<bytes.size();++i) probe(Bytes(bytes).first(i));
        for (unsigned i=0;i<bits;++i) {
            Data changed=bytes;
            changed[i/8]^=1u<<(i%8);
            probe(changed);
        }
        ++cases;
    }
    CHECK(cases==total && cases>=73);
    std::printf("SSF examples %u, maximum spectral error %.12g\n",cases,peak);
    unsigned seed=0x9137;
    for (unsigned i=0;i<2048;++i) {
        Data bytes(i%192+1);
        for (auto& b:bytes) { seed=seed*22695477u+1; b=seed>>24; }
        bytes[0]=(bytes[0]&63)|64;
        try { decoder.decode(bytes,1,i%1021,i%2 ? 1920 : 512); } catch (Error) {}
    }
}

TEST(speech_predictor) {
    MusicAsf d(books());
    auto load=[](const char* name) {
        std::ifstream f(name,std::ios::binary);
        CHECK(bool(f));
        return Data(std::istreambuf_iterator<char>(f),{});
    };
    Data start=load(".build/speech-start"), next=load(".build/speech-next");
    auto predict=[&]{return d.decode(next,1,1,384,1,{},false);};
    rejects(predict);
    d.decode(start,1,0,384);
    auto out=predict();
    std::ifstream ref(".build/speech-predicted",std::ios::binary);
    for (int i=0;i<127;++i) {
        double expected=0;
        CHECK(bool(ref.read(reinterpret_cast<char*>(&expected),sizeof(expected))));
        CHECK(std::abs(out.lines[0][i]-expected)<1e-9);
    }
    d.decode(start,1,2,384);
    CHECK(predict().lines==out.lines);
    d.decode(start,1,0,384);
    next=load(".build/speech-unscaled");
    out=predict();
    std::ifstream scaled(".build/speech-scaled",std::ios::binary);
    for (int i=0;i<127;++i) {
        double expected=0;
        CHECK(bool(scaled.read(reinterpret_cast<char*>(&expected),sizeof(expected))));
        CHECK(std::abs(out.lines[0][i]-expected)<1e-9);
    }
    rejects([&]{d.decode(load(".build/speech-gap"),1,0,384);},Error::unsupported);
}
