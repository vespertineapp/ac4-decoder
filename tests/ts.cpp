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

namespace {
// Direct long division by x^32 + 0x04c11db7. The register is initialized
// by complementing the leading word, then appending 32 zero coefficients.
Data psi(unsigned table,unsigned id,const Data& body,unsigned number=0,unsigned last=0,
         unsigned version=0,bool current=true) {
    Writer w;
    w.put(8,table);
    w.put(4,11);
    w.put(12,9+body.size());
    w.put(16,id);
    w.put(2,3);
    w.put(5,version);
    w.put(1,current);
    w.put(8,number);
    w.put(8,last);
    auto& out=w.data;
    out.insert(out.end(),body.begin(),body.end());
    Data copy=out;
    for (unsigned i=0;i<4;++i) copy[i]^=255;
    copy.resize(out.size()+4);
    for (size_t i=0;i<out.size()*8;++i) {
        if (!(copy[i/8]&(128>>(i%8)))) continue;
        for (unsigned j=0;j<=32;++j)
            if ((0x104c11db7ULL>>(32-j))&1) copy[(i+j)/8]^=128>>((i+j)%8);
    }
    out.insert(out.end(),copy.end()-4,copy.end());
    return out;
}
Data pointer(const Data& section) {
    Data body{0};
    body.insert(body.end(),section.begin(),section.end());
    return body;
}
Data wrapPackets(Bytes file,unsigned width) {
    Data out;
    uint8_t stamp=0xac;
    while (!file.empty()) {
        if (width==192) out.insert(out.end(),4,stamp);
        out.insert(out.end(),file.begin(),file.begin()+188);
        if (width==204) out.insert(out.end(),16,stamp);
        file=file.subspan(188);
        ++stamp;
    }
    return out;
}
const Data association=psi(0,1,{0,42,0xe1,0});
const Data serviceBody={0xe2,0,0xf0,0, 6,0xe2,0,0xf0,10,0x7f,2,0x15,0,10,4,'e','n','g',0};
const Data service=psi(2,42,serviceBody);
}

TEST(transport_packet_grids_and_programmes) {
    auto full=serviceBody;
    full.insert(full.end(),{
        6,0xe2,1,0xf0,16,5,4,'A','C','-','4',10,8,'F','R','A',3,'d','e','u',2,
        6,0xe2,2,0xf0,0,   // private PES with payload evidence only
        6,0xe2,3,0xf0,0,   // private PES without evidence
        27,0xe2,4,0xf0,0   // video
    });
    auto map=psi(2,42,full);
    auto audio=access(true,4,384);
    for (unsigned split=1;split<map.size();++split) {
        Data file;
        auto first=pointer(map);
        appendPacket(file,256,15,true,Bytes(first).first(1+split));
        appendPacket(file,256,15,true,Bytes(first).first(1+split)); // duplicate across stamp change
        appendPacket(file,256,0,false,Bytes(map).subspan(split));
        appendPacket(file,0,3,true,pointer(association)); // PMT before PAT
        unsigned count=1;
        packets(file,512,asPes(audio),count);
        packets(file,514,asPes(audio),count);
        for (unsigned width:{188,192,204}) {
            auto capture=wrapPackets(file,width);
            auto result=transportMap(capture);
            CHECK(result.patComplete && !result.mappingChanged && result.psiErrors==0);
            CHECK(result.packetSize==width && result.head==0 && result.tail==0);
            CHECK(result.candidates==std::vector<unsigned>({512,514}));
            CHECK(result.services.size()==3);
            auto& en=result.services.at(0);
            CHECK(en.program==42 && en.pmtPid==256 && en.pid==512 && en.payload && en.descriptor);
            CHECK(en.languages.at(0).code=="eng" && en.languages.at(0).audioType==0);
            auto& fr=result.services.at(1);
            CHECK(fr.pid==513 && fr.registration && !fr.payload && !fr.descriptor);
            CHECK(fr.languages.at(0).code=="fra" && fr.languages.at(0).audioType==3);
            CHECK(fr.languages.at(1).code=="deu" && fr.languages.at(1).audioType==2);
            auto& other=result.services.at(2);
            CHECK(other.pid==514 && other.payload && !other.descriptor && other.languages.empty());
            CHECK(transportExtract(capture,512).stream==audio);
            capture.insert(capture.begin(),17,0);
            capture.insert(capture.end(),25,0);
            rejects([&]{transportExtract(capture,512);});
            result=transportMap(capture,true);
            CHECK(result.packetSize==width && result.head==17 && result.tail==25);
            CHECK(transportExtract(capture,512,true).stream==audio);
            capture[17+6*width+(width==192?4:0)]^=1;
            rejects([&]{transportExtract(capture,512,true);});
        }
    }
}

TEST(transport_sections_and_versions) {
    Data file;
    auto p1=psi(0,7,{0,0,0xe0,16},0,2);
    auto p2=psi(0,7,{0,42,0xe1,0},1,2);
    auto p3=psi(0,7,{0,43,0xe1,1},2,2);
    appendPacket(file,0,1,true,Bytes(pointer(p1)).first(p1.size()-1));
    appendPacket(file,256,4,true,pointer(service));
    CHECK(!transportMap(file).patComplete && transportMap(file).services.empty());
    Data rest{2,p1[p1.size()-2],p1.back()};
    rest.insert(rest.end(),p2.begin(),p2.end());
    rest.insert(rest.end(),p3.begin(),p3.end());
    rest.resize(184,255);
    appendPacket(file,0,2,true,rest);
    auto result=transportMap(file);
    CHECK(result.patComplete && result.services.size()==1 && result.psiErrors==0);
    auto changed=serviceBody;
    changed[6]=1;
    appendPacket(file,256,5,true,pointer(psi(2,42,changed,0,0,1,false)));
    appendPacket(file,256,6,true,pointer(psi(2,42,serviceBody,0,0,1)));
    result=transportMap(file);
    CHECK(result.services.size()==1 && !result.mappingChanged);
    auto conflict=file;
    appendPacket(conflict,256,7,true,pointer(psi(2,42,changed,0,0,2)));
    result=transportMap(conflict);
    CHECK(result.mappingChanged && result.services.empty());
    appendPacket(file,0,3,true,pointer(psi(0,7,{0,42,0xe1,1},1,2,1)));
    result=transportMap(file);
    CHECK(result.mappingChanged && result.services.empty());
    Data mixed;
    appendPacket(mixed,0,1,true,pointer(p1));
    appendPacket(mixed,0,2,true,pointer(psi(0,7,{0,42,0xe1,0},1,2,1)));
    appendPacket(mixed,0,3,true,pointer(p3));
    CHECK(!transportMap(mixed).patComplete);
}

TEST(transport_bad_map_keeps_payload_evidence) {
    auto audio=access(true,0);
    auto damaged=[&](const Data& pat,const Data& pmt) {
        Data file;
        appendPacket(file,0,0,true,pointer(pat));
        appendPacket(file,256,0,true,pointer(pmt));
        appendPacket(file,512,1,true,asPes(audio));
        auto result=transportMap(file);
        CHECK(result.services.empty() && result.psiErrors>0);
        CHECK(result.candidates==std::vector<unsigned>({512}));
        CHECK(transportExtract(file,512).stream==audio);
    };
    auto pat=association;
    pat.back()^=1;
    damaged(pat,service);
    damaged(psi(0,1,{0,42,0xe1,0,0,42,0xe1,1}),service);
    damaged(association,psi(2,43,serviceBody)); // wrong link
    for (unsigned i=0;i<service.size()*8;++i) {
        auto copy=service;
        copy[i/8]^=128>>(i%8);
        if (i>=12 && i<24) continue; // a longer incomplete section is legal at the tail
        damaged(association,copy);
    }
    for (unsigned i:{3,8,10,12,15}) {
        auto body=serviceBody;
        body[i]=255; // overrun or illegal language
        damaged(association,psi(2,42,body));
    }
    Data file;
    appendPacket(file,0,3,true,pointer(association));
    appendPacket(file,256,1,true,Bytes(pointer(service)).first(11));
    appendPacket(file,256,3,false,Bytes(service).subspan(10)); // continuity gap
    appendPacket(file,256,4,true,Data{2,0,0}); // pointer past end
    auto result=transportMap(file);
    CHECK(result.services.empty() && result.psiErrors==2);
    appendPacket(file,256,5,true,pointer(service));
    CHECK(transportMap(file).services.size()==1);
}

TEST(transport_partial_prefix_continuity) {
    Data file;
    auto audio=access(true,0);
    auto pes=asPes(audio);
    appendPacket(file,512,0,true,Bytes(pes).first(4));
    appendPacket(file,512,1,false,Bytes(pes).subspan(4,4));
    appendPacket(file,512,1,false,Bytes(pes).subspan(4,4));
    appendPacket(file,512,2,false,Bytes(pes).subspan(8));
    CHECK(transportCandidates(file)==std::vector<unsigned>({512}));
    CHECK(transportExtract(file,512).stream==audio);
    file[188*3+3]^=4;
    CHECK(transportCandidates(file).empty());
    rejects([&]{transportExtract(file,512);});
    Data broken;
    appendPacket(broken,512,0,true,pes);
    appendPacket(broken,512,1,true,pes);
    broken[188]=0; // cannot hide a missing sync under a different stride
    rejects([&]{transportExtract(broken,512,true);});
}

namespace {
struct ReaderCapture {
    Data tail;
    uint64_t prefix{},failAt=UINT64_MAX;
    size_t reads{},largest{};
    VAC4Reader reader() {
        VAC4Reader r{};
        r.size=prefix+tail.size();
        r.context=this;
        r.read_at=[](void* ctx,uint64_t offset,uint8_t* dst,size_t count)->size_t {
            auto& source=*static_cast<ReaderCapture*>(ctx);
            ++source.reads;
            source.largest=std::max(source.largest,count);
            if (offset>=source.failAt) return count-1;
            CHECK(offset<=source.prefix+source.tail.size());
            CHECK(count<=source.prefix+source.tail.size()-offset);
            // A virtual run of null PID packets, followed by the actual fixture.
            if (offset<source.prefix) {
                const auto n=std::min<uint64_t>(count,source.prefix-offset);
                std::fill_n(dst,n,255);
                for (size_t i=(188-offset%188)%188;i<n;i+=188) dst[i]=71;
                offset+=n;
                dst+=n;
                if (count==n) return count;
                std::copy_n(source.tail.begin(),count-n,dst);
            } else std::copy_n(source.tail.begin()+(offset-source.prefix),count,dst);
            return count;
        };
        return r;
    }
};
}

TEST(transport_file_reader) {
    ReaderCapture file;
    constexpr unsigned perBlock=(256u<<10)/188;
    // Split the PMT at a read boundary, and straddle the next one with
    // a duplicate packet. Retaining packet spans across refills would
    // corrupt continuity checks.
    file.prefix=(perBlock-1)*188;
    appendPacket(file.tail,256,0,true,Bytes(pointer(service)).first(5));
    appendPacket(file.tail,256,1,false,Bytes(service).subspan(4));
    appendPacket(file.tail,0,0,true,pointer(association));
    while (file.tail.size()<perBlock*188) appendPacket(file.tail,8191,0,false,{});
    const auto audio=access(true,10);
    const auto pes=asPes(audio);
    appendPacket(file.tail,512,5,true,pes);
    appendPacket(file.tail,512,5,true,pes);
    auto selected=transportExtractReader(file.reader(),512);
    CHECK(selected.stream==audio && selected.duplicates==1);
    auto map=transportMapReader(file.reader());
    CHECK(map.patComplete && map.services.size()==1 && map.services.front().payload);
    CHECK(file.largest<=(256u<<10) && file.reads==9);
    file.failAt=1;
    rejects([&]{transportMapReader(file.reader());},Error::container);
    rejects([&]{transportExtractReader(file.reader(),512);},Error::container);
    auto bad=file.reader();
    bad.size=(uint64_t(64)<<30)+1;
    rejects([&]{transportMapReader(bad);},Error::limit);
    bad=file.reader();
    bad.read_at=nullptr;
    rejects([&]{transportMapReader(bad);},Error::container);
    // Above the old whole-file ceiling without a large allocation or fixture.
    file.prefix=(uint64_t(256u<<20)/188+1)*188;
    file.failAt=UINT64_MAX;
    CHECK(transportExtractReader(file.reader(),512).stream==audio);
}
