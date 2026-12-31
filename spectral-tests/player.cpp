#include "check.hpp"
#include "vespertine_ac4.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <memory>
#include <random>

using namespace test;
namespace {
Data bytes(const char* name) {
    std::ifstream f(name,std::ios::binary);
    CHECK(f);
    return Data(std::istreambuf_iterator<char>(f),{});
}
using Handle=std::unique_ptr<VAC4Decoder,decltype(&vac4_close)>;
Handle openFixture(const char* path,const VAC4Options* options=nullptr) {
    auto data=bytes(path);
    VAC4Decoder* decoder=nullptr;
    CHECK(vac4_open(data.data(),data.size(),".build",options,&decoder)==VAC4_OK);
    return {decoder,vac4_close};
}
}
TEST(player_pcm_and_cursor) {
    auto handle=openFixture(".build/seek-13");
    auto* d=handle.get();
    VAC4Info info{};
    CHECK(vac4_describe(d,&info)==VAC4_OK);
    CHECK(info.frames==42*2048 && info.channels==1 && info.sample_rate==48000);
    CHECK(vac4_speaker(d,0)==VAC4_CENTER && vac4_speaker(d,1)==VAC4_UNKNOWN);
    auto expected=bytes(".build/seek-expected");
    std::vector<float> pcm(info.frames);
    size_t got=0;
    CHECK(vac4_decode_block(d,pcm.data(),pcm.size(),&got)==VAC4_OK && got==info.frames);
    CHECK(expected.size()==pcm.size()*sizeof(float));
    // Analytic cosine with the generated scalefactors and overlap. Allow
    // finite QMF reconstruction error. Include the measured bank delay.
    constexpr unsigned delay=352+577+384;
    for (size_t i=delay;i<pcm.size();++i) {
        float sample;
        std::memcpy(&sample,expected.data()+(i-delay)*sizeof(float),sizeof(float));
        CHECK(std::abs(32768.*pcm[i]-sample)<1.e-7);
    }
    float block[129];
    CHECK(vac4_decode_block(d,block,129,&got)==VAC4_END && !got);
    CHECK(std::all_of(block,block+129,[](float x){return x==0;}));
    CHECK(vac4_reset(d)==VAC4_OK);
    CHECK(vac4_decode_block(d,block,129,&got)==VAC4_OK && got==129);
    CHECK(std::equal(block,block+129,pcm.begin()));
    CHECK(vac4_seek(d,info.frames-7)==VAC4_OK);
    CHECK(vac4_seek(d,UINT64_MAX)==VAC4_RANGE);
    CHECK(vac4_decode_block(d,block,129,&got)==VAC4_OK && got==7);
    CHECK(std::equal(block,block+7,pcm.end()-7));
    CHECK(std::all_of(block+7,block+129,[](float x){return x==0;}));
    CHECK(vac4_seek(d,info.frames)==VAC4_OK);
    CHECK(vac4_seek(d,65503)==VAC4_OK);
    CHECK(vac4_decode_block(d,block,129,&got)==VAC4_OK && got==129);
    CHECK(std::equal(block,block+129,pcm.begin()+65503));
}

TEST(player_layout_and_capacity) {
    VAC4Options config{};
    config.render_channels=12;
    auto handle=openFixture(".build/object-options-0",&config);
    auto* d=handle.get();
    VAC4Info info{};
    CHECK(vac4_describe(d,&info)==VAC4_OK && info.channels==12);
    CHECK(vac4_speaker(d,3)==VAC4_LFE && vac4_speaker(d,11)==VAC4_TOP_BACK_RIGHT);
    float block[25]={};
    size_t got=44;
    CHECK(vac4_decode_block(d,block,25,&got)==VAC4_INVALID && !got);
    CHECK(vac4_decode_block(d,block,24,&got)==VAC4_OK && got==2);
    CHECK(vac4_decode_block(d,block,SIZE_MAX,&got)==VAC4_INVALID && !got);
    CHECK(vac4_decode_block(d,nullptr,24,&got)==VAC4_INVALID && !got);
    CHECK(vac4_decode_block(d,block,24,nullptr)==VAC4_INVALID);
    CHECK(vac4_describe(d,nullptr)==VAC4_INVALID);
    auto in=bytes(".build/seek-13");
    config={};
    config.max_pcm_bytes=42*2048*4-1;
    VAC4Decoder* bad=d;
    CHECK(vac4_open(in.data(),in.size(),".build",&config,&bad)==VAC4_LIMIT && !bad);
    ++config.max_pcm_bytes;
    CHECK(openFixture(".build/seek-13",&config));
    config.flags=UINT32_MAX;
    CHECK(vac4_open(in.data(),in.size(),".build",&config,&bad)==VAC4_INVALID && !bad);
}

TEST(player_rejects_damage) {
    auto src=bytes(".build/seek-3");
    VAC4Decoder* decoder=nullptr;
    CHECK(vac4_open(nullptr,1,".build",nullptr,&decoder)==VAC4_INVALID);
    CHECK(vac4_open(src.data(),SIZE_MAX,".build",nullptr,&decoder)==VAC4_LIMIT);
    CHECK(vac4_open(src.data(),src.size(),".build",nullptr,nullptr)==VAC4_INVALID);
    CHECK(vac4_open(src.data(),src.size(),".build/absent",nullptr,&decoder)==VAC4_TABLES);
    CHECK(vac4_reset(nullptr)==VAC4_INVALID && vac4_seek(nullptr,1)==VAC4_INVALID);
    CHECK(vac4_speaker(nullptr,0)==VAC4_UNKNOWN);
    vac4_close(nullptr);
    auto probe=[&](const Data& in,size_t size) {
        auto status=vac4_open(in.data(),size,".build",nullptr,&decoder);
        Handle handle(decoder,vac4_close);
        CHECK((status==VAC4_OK)==bool(handle));
        return status;
    };
    CHECK(probe(src,src.size()-1)!=VAC4_OK);
    // Isolate one sync frame. No proper prefix can be a complete stream.
    size_t first=4+256u*src.at(2)+src.at(3);
    CHECK(first<src.size() && probe(src,first)==VAC4_OK);
    for (size_t n=0;n<first;++n) CHECK(probe(src,n)!=VAC4_OK);
    src.resize(first);
    for (size_t i=0;i<first*8;++i) {
        auto changed=src;
        changed[i/8]^=1u<<(i%8);
        probe(changed,first);
    }
    std::mt19937 random(11988);
    for (unsigned j=0;j<64;++j) {
        Data in(1+random()%256);
        for (auto& x:in) x=uint8_t(random());
        probe(in,in.size());
    }
}

namespace {
struct ReadProbe {
    Data bytes;
    size_t requests{},transferred{},largest{};
    bool fail{};
    uint64_t failAt=UINT64_MAX;
    std::vector<std::pair<uint64_t,uint32_t>> samples;
    static size_t read(void* context,uint64_t offset,uint8_t* dst,size_t count) {
        auto& p=*static_cast<ReadProbe*>(context);
        ++p.requests;
        if(p.fail || offset>=p.failAt || offset>p.bytes.size() || count>p.bytes.size()-offset) return 0;
        p.transferred+=count;
        p.largest=std::max(p.largest,count);
        std::memcpy(dst,p.bytes.data()+offset,count);
        return count;
    }
    static int sample(void* context,uint32_t i,uint64_t* offset,uint32_t* size) {
        auto& p=*static_cast<ReadProbe*>(context);
        if(i>=p.samples.size()) return 0;
        *offset=p.samples[i].first;
        *size=p.samples[i].second;
        return 1;
    }
    VAC4Reader reader() {
        VAC4Reader r{};
        r.context=this;r.size=bytes.size();r.read_at=read;
        return r;
    }
};
}
TEST(player_read_at_index_seek_and_failure) {
    ReadProbe p;
    p.bytes=bytes(".build/seek-3");
    for(size_t i=0;i<p.bytes.size();) {
        size_t n=256u*p.bytes.at(i+2)+p.bytes.at(i+3);
        CHECK(n>0 && n<=p.bytes.size()-i-4);
        p.samples.emplace_back(i+4,n);
        i+=n+4;
    }
    auto expected=openFixture(".build/seek-3");
    VAC4Info info{};
    CHECK(vac4_describe(expected.get(),&info)==VAC4_OK);
    std::vector<float> truth(info.frames*info.channels);
    size_t got=0;
    CHECK(vac4_decode_block(expected.get(),truth.data(),truth.size(),&got)==VAC4_OK && got==info.frames);
    for(bool samples:{false,true}) {
        auto r=p.reader();
        if(samples) {r.sample_at=ReadProbe::sample;r.sample_count=uint32_t(p.samples.size());}
        p.requests=p.transferred=p.largest=0;
        VAC4Decoder* out=nullptr;
        CHECK(vac4_open_reader(&r,".build",nullptr,&out)==VAC4_OK);
        Handle d(out,vac4_close);
        CHECK(p.transferred<p.bytes.size() && p.largest<16);
        float block[997];
        auto before=p.requests;
        CHECK(vac4_read_ready(out,block,997,&got)==VAC4_NOT_READY && !got && p.requests==before);
        CHECK(vac4_prepare(out,997)==VAC4_OK);
        before=p.requests;
        CHECK(vac4_read_ready(out,block,997,&got)==VAC4_OK && got==997 && p.requests==before);
        CHECK(std::equal(block,block+997,truth.begin()));
        for(auto pos:{2000u,61111u,3199u,0u,16555u,65521u}) {
            CHECK(vac4_seek(out,pos)==VAC4_OK);
            CHECK(vac4_decode_block(out,block,997,&got)==VAC4_OK && got==997);
            CHECK(std::equal(block,block+997,truth.begin()+pos));
        }
        CHECK(vac4_reset(out)==VAC4_OK);
        p.fail=true;
        CHECK(vac4_decode_block(out,block,997,&got)==VAC4_IO && !got);
        CHECK(std::all_of(block,block+997,[](float x){return x==0;}));
        p.fail=false;
        CHECK(vac4_decode_block(out,block,997,&got)==VAC4_OK);
        CHECK(std::equal(block,block+997,truth.begin()));
    }
    VAC4Decoder* out=nullptr;
    auto bad=p.reader();
    bad.size--;
    CHECK(vac4_open_reader(&bad,".build",nullptr,&out)!=VAC4_OK && !out);
    bad=p.reader();bad.sample_at=ReadProbe::sample;bad.sample_count=1;
    p.samples[0].first=UINT64_MAX;
    CHECK(vac4_open_reader(&bad,".build",nullptr,&out)!=VAC4_OK && !out);
    bad=p.reader();p.fail=true;
    CHECK(vac4_open_reader(&bad,".build",nullptr,&out)==VAC4_IO && !out);
}
TEST(player_reader_extended_crc_and_damage) {
    ReadProbe p;
    auto fixture=bytes(".build/seek-3");
    unsigned size=256u*fixture.at(2)+fixture.at(3);
    CHECK(size+4<fixture.size());
    p.bytes={0xac,0x41,0xff,0xff,0,uint8_t(size>>8),uint8_t(size)};
    p.bytes.insert(p.bytes.end(),fixture.begin()+4,fixture.begin()+4+size);
    unsigned reg=0;
    for(size_t j=2;j<p.bytes.size();++j){
        reg^=unsigned(p.bytes[j])<<8;
        for(int k=0;k<8;++k) reg=((reg<<1)&0xffff)^((reg&0x8000)?0x8005:0);
    }
    p.bytes.push_back(uint8_t(reg>>8));
    p.bytes.push_back(uint8_t(reg));
    auto probeReader=[&](){
        VAC4Decoder* out=nullptr;
        auto r=p.reader();
        auto rc=vac4_open_reader(&r,".build",nullptr,&out);
        Handle h(out,vac4_close);
        if(rc!=VAC4_OK) return rc;
        return vac4_prepare(out,1);
    };
    CHECK(probeReader()==VAC4_OK);
    p.bytes.back()^=1;
    CHECK(probeReader()==VAC4_CRC);
    p.bytes.back()^=1;
    auto original=p.bytes;
    for(size_t i=0;i<original.size();++i) {
        p.bytes.resize(i);
        CHECK(probeReader()!=VAC4_OK);
        p.bytes=original;
    }
    std::mt19937 random(9023);
    for(unsigned j=0;j<64;++j) {
        p.bytes=original;
        p.bytes[random()%p.bytes.size()]^=1u<<(random()%8);
        probeReader();
        p.bytes.resize(1+random()%128);
        for(auto& x:p.bytes) x=uint8_t(random());
        probeReader();
    }
}
TEST(player_reader_stops_at_large_toc) {
    ReadProbe p;
    p.bytes=bytes(".build/seek-long-toc");
    auto r=p.reader();
    VAC4Decoder* out=nullptr;
    CHECK(vac4_open_reader(&r,".build",nullptr,&out)==VAC4_OK);
    Handle h(out,vac4_close);
    CHECK(p.transferred<=4+3+96);
    CHECK(vac4_prepare(out,1)==VAC4_OK);
}

TEST(player_failed_refill_never_exposes_a_partial_window) {
    ReadProbe p;
    p.bytes=bytes(".build/seek-3");
    auto r=p.reader();
    VAC4Decoder* out=nullptr;
    CHECK(vac4_open_reader(&r,".build",nullptr,&out)==VAC4_OK);
    Handle h(out,vac4_close);
    CHECK(vac4_prepare(out,997)==VAC4_OK);
    p.failAt=p.bytes.size()/3;
    CHECK(vac4_prepare(out,65536)==VAC4_IO);
    float sample=1;
    size_t n=1;
    CHECK(vac4_read_ready(out,&sample,1,&n)==VAC4_NOT_READY && !n && sample==0);
    p.failAt=UINT64_MAX;
    CHECK(vac4_prepare(out,65536)==VAC4_OK);
    std::vector<float> block(65536);
    CHECK(vac4_read_ready(out,block.data(),block.size(),&n)==VAC4_OK && n==block.size());
    auto compare=openFixture(".build/seek-3");
    std::vector<float> expected(block.size());
    CHECK(vac4_decode_block(compare.get(),expected.data(),expected.size(),&n)==VAC4_OK);
    CHECK(n==expected.size() && block==expected);
}

TEST(approximate_seek_then_exact_replay) {
    for (auto path:{".build/seek-13",".build/seek-3",".build/seek-2"}) {
        auto exact=openFixture(path), player=openFixture(path);
        VAC4Info info{};
        CHECK(vac4_describe(player.get(),&info)==VAC4_OK);
        std::vector<float> reference(info.frames);
        size_t got{};
        CHECK(vac4_decode_block(exact.get(),reference.data(),reference.size(),&got)==VAC4_OK);
        const auto pos=info.frames-6000;
        VAC4SeekResult result{};
        CHECK(vac4_seek_fast(player.get(),pos,3,&result)==VAC4_OK);
        CHECK(result.approximate && result.settling_frames==3);
        std::vector<float> cut(4096);
        CHECK(vac4_read_ready(player.get(),cut.data(),cut.size(),&got)==VAC4_OK && got==cut.size());
        CHECK(vac4_seek_fast(player.get(),pos,0,&result)==VAC4_OK);
        CHECK(result.approximate && !result.settling_frames);
        CHECK(vac4_seek_fast(player.get(),info.frames+1,7,&result)==VAC4_RANGE);
        CHECK(vac4_read_ready(player.get(),cut.data(),cut.size(),&got)==VAC4_OK);
        CHECK(!std::equal(cut.begin(),cut.end(),reference.begin()+pos));
        CHECK(vac4_seek(player.get(),pos)==VAC4_OK);
        CHECK(vac4_read_ready(player.get(),cut.data(),cut.size(),&got)==VAC4_NOT_READY);
        CHECK(vac4_decode_block(player.get(),cut.data(),cut.size(),&got)==VAC4_OK);
        CHECK(std::equal(cut.begin(),cut.end(),reference.begin()+pos));
        CHECK(vac4_seek_fast(player.get(),1,VAC4_DEFAULT_PREROLL,&result)==VAC4_OK);
        CHECK(result.approximate && !result.settling_frames);
        CHECK(vac4_seek_fast(player.get(),info.frames,2,&result)==VAC4_END);
        CHECK(vac4_seek_fast(player.get(),0,3,nullptr)==VAC4_INVALID);
        CHECK(vac4_reset(player.get())==VAC4_OK);
        CHECK(vac4_decode_block(player.get(),cut.data(),cut.size(),&got)==VAC4_OK);
        CHECK(std::equal(cut.begin(),cut.end(),reference.begin()));
    }
}

namespace {
void rejectSelection(const char* path,VAC4Options options,VAC4Status expected) {
    ReadProbe input;
    input.bytes=bytes(path);
    auto reader=input.reader();
    for (bool callback:{false,true}) {
        VAC4Decoder* out=nullptr;
        auto result=callback?vac4_open_reader(&reader,".build",&options,&out):
            vac4_open(input.bytes.data(),input.bytes.size(),".build",&options,&out);
        Handle handle(out,vac4_close);
        CHECK(result==expected && !handle);
    }
}
}
TEST(player_requires_objects_at_open) {
    for (unsigned width:{12,6,16}) {
        rejectSelection(".build/seek-dual",{1,width,0,0},VAC4_UNSUPPORTED);
        VAC4Options opt{0,width,0,0};
        CHECK(openFixture(".build/object-options-0",&opt));
    }
}
TEST(player_end_of_presentations) {
    for (unsigned i:{1u,7u,UINT32_MAX}) {
        rejectSelection(".build/seek-13",{i,0,0,0},VAC4_RANGE);
        rejectSelection(".build/seek-13",{i,12,0,0},VAC4_RANGE);
    }
    VAC4Options second{1,0,0,0};
    CHECK(openFixture(".build/seek-dual",&second));
    rejectSelection(".build/seek-dual",{2,0,0,0},VAC4_RANGE);
    rejectSelection(".build/object-options-0",{2,12,0,0},VAC4_RANGE);
    rejectSelection(".build/object-options-0",{0,0,0,0},VAC4_UNSUPPORTED);
}

TEST(player_active_columns) {
    CHECK(vac4_active_columns(nullptr)==0);
    CHECK(vac4_active_columns(openFixture(".build/seek-13").get())==1);
    VAC4Options render{0,12,0,0};
    CHECK(vac4_active_columns(openFixture(".build/object-options-0",&render).get())==0xfff);
    for (unsigned flags=0;flags<16;++flags) {
        const auto path=".build/carrier-"+std::to_string(flags);
        ReadProbe p;
        p.bytes=bytes(path.c_str());
        auto r=p.reader();
        VAC4Decoder* out=nullptr;
        CHECK(vac4_open_reader(&r,".build",nullptr,&out)==VAC4_OK);
        Handle d(out,vac4_close);
        p.fail=true;
        VAC4Info info{};
        const unsigned width=flags==7?12:11+flags%4;
        CHECK(vac4_describe(out,&info)==VAC4_OK && info.channels==width);
        unsigned expected=(1u<<width)-1;
        if (!(flags&8)) expected&=~(3u<<7);
        if (!(flags&4)) expected&=~(1u<<2);
        if (!(flags&2)) expected&=~(3u<<9);
        if (!(flags&1)) expected&=~(3u<<5);
        CHECK(vac4_active_columns(out)==expected);
        CHECK(vac4_speaker(out,7)==VAC4_BACK_LEFT && vac4_speaker(out,8)==VAC4_BACK_RIGHT);
        if (flags==7) CHECK(expected==0xe7f && vac4_speaker(out,11)==VAC4_LFE);
    }
}
