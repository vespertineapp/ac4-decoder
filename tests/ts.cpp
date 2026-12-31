#include "check.hpp"
#include "ts.hpp"
#include <algorithm>
#include <random>
using namespace test;
namespace {
void appendPacket(Data& out,unsigned pid,unsigned counter,bool start,Bytes payload) {
    CHECK(payload.size()<=184);
    bool adapt=payload.size()!=184;
    out.push_back(71);
    out.push_back((start?64:0)|(pid>>8));
    out.push_back(pid&255);
    out.push_back((adapt?32:0)|(payload.empty()?0:16)|(counter&15));
    if (adapt) {
        out.push_back(183-payload.size());
        if (payload.size()<183) {
            out.push_back(0);
            out.insert(out.end(),182-payload.size(),255);
        }
    }
    out.insert(out.end(),payload.begin(),payload.end());
}
Data asPes(Data audio) {
    Writer w;
    w.put(32,445);
    w.put(16,8+audio.size());
    w.put(8,132);
    w.put(8,128);
    w.put(8,5);
    w.put(8,33);
    w.put(16,1);
    w.put(16,1);
    w.data.insert(w.data.end(),audio.begin(),audio.end());
    return w.data;
}
Data access(bool first,unsigned sequence,unsigned padding=0) {
    Writer w;
    w.prefix(0,13,sequence,0,0,true,-1,first);
    auto raw=w.finish({1+padding});
    Data sync{172,64,uint8_t(raw.size()>>8),uint8_t(raw.size())};
    sync.insert(sync.end(),raw.begin(),raw.end());
    return sync;
}
void packets(Data& out,unsigned id,Bytes pes,unsigned& count) {
    bool first=true;
    while (!pes.empty()) {
        auto n=std::min<size_t>(184,pes.size());
        appendPacket(out,id,count++,first,pes.first(n));
        first=false;
        pes=pes.subspan(n);
    }
}
}
TEST(transport_stream_paths) {
    for (unsigned split=1;split<=184;++split) {
        auto one=access(true,4,360),two=access(false,5);
        one.insert(one.end(),two.begin(),two.end());
        auto pes=asPes(one);
        Data file;
        unsigned count=15,other=6;
        packets(file,55,asPes(two),other);
        appendPacket(file,512,count++,true,Bytes(pes).first(split));
        appendPacket(file,512,15,false,{});
        Data tail(pes.begin()+split,pes.end());
        appendPacket(file,512,count++,false,Bytes(tail).first(184));
        appendPacket(file,512,0,false,Bytes(tail).first(184));
        size_t at=184;
        while (at<tail.size()) {
            auto n=std::min<size_t>(184,tail.size()-at);
            appendPacket(file,512,count++,false,Bytes(tail).subspan(at,n));
            at+=n;
        }
        auto three=access(true,6);
        packets(file,512,asPes(three),count);
        packets(file,62,asPes(Data(25,1)),other);
        one.insert(one.end(),three.begin(),three.end());
        auto candidates=transportCandidates(file);
        CHECK((candidates==std::vector<unsigned>{55,512}));
        auto selected=transportExtract(file,512);
        CHECK(selected.stream==one && selected.pes==2 && selected.frames==3 && selected.duplicates==1);
        CHECK(transportExtract(file,55).stream==two);
        rejects([&]{transportExtract(file,62);});
        rejects([&]{transportExtract(file,63);});
        rejects([&]{transportExtract(file,8191);});
    }
}
TEST(transport_stream_edges) {
    Data file(37,1);
    unsigned count=1;
    appendPacket(file,1023,count++,false,Data(10));
    auto start=access(false,7),next=access(true,8),last=access(false,9,780);
    packets(file,1023,asPes(start),count);
    packets(file,1023,asPes(next),count);
    packets(file,1023,asPes(last),count);
    file.resize(file.size()-229);
    rejects([&]{transportExtract(file,1023);});
    CHECK((transportCandidates(file,true)==std::vector<unsigned>{1023}));
    auto body=transportExtract(file,1023,true);
    CHECK(body.stream==next && body.skipped==1 && body.frames==1);
    CHECK(body.head==37 && body.tail==147 && body.fragments==2);
    auto broken=file;
    broken[37+2*188+3]^=4;
    rejects([&]{transportExtract(broken,1023,true);});
    broken=file;
    broken[37+188+1]|=128;
    rejects([&]{transportExtract(broken,1023,true);});
    broken=file;
    broken[37+188+3]|=64;
    rejects([&]{transportExtract(broken,1023,true);});
}
TEST(transport_stream_damage) {
    unsigned count=4;
    Data file;
    packets(file,4012,asPes(access(true,0,400)),count);
    CHECK(file.size()==3*188);
    auto probe=[](Bytes data) {
        for (bool trim:{false,true}) {
            try {
                for (unsigned id:transportCandidates(data,trim)) CHECK(id<8191);
                auto selected=transportExtract(data,4012,trim);
                CHECK(selected.frames>=selected.pes && selected.stream.size()<=data.size());
            } catch (Error) {}
        }
    };
    for (unsigned i=0;i<file.size();++i) {
        rejects([&]{transportExtract(Bytes(file).first(i),4012);});
        probe(Bytes(file).first(i));
    }
    for (unsigned i=0;i<file.size()*8;++i) {
        Data copy=file;
        copy[i/8]^=128>>(i%8);
        probe(copy);
    }
    std::mt19937 rng(188);
    for (unsigned i=0;i<5000;++i) {
        Data bytes(i%4?188*(1+rng()%7):rng()%940);
        for (auto& b:bytes) b=rng();
        if (i%4) for (unsigned j=0;j<bytes.size();j+=188) {
            bytes[j]=71;bytes[j+1]=15|(rng()&64);bytes[j+2]=172;
        }
        probe(bytes);
    }
}
