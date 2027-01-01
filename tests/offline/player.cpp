#include "check.hpp"
#include "vespertine_ac4.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <memory>
#include <random>
using namespace test;
namespace {
using Handle=std::unique_ptr<VAC4Decoder,decltype(&vac4_close)>;
struct Source {
    Data bytes;
    size_t reads{},limit=SIZE_MAX;
    explicit Source(const char* name) {
        std::ifstream file(std::string(".build/")+name,std::ios::binary);
        CHECK(file);
        bytes.assign(std::istreambuf_iterator<char>(file),{});
    }
    static size_t read(void* context,uint64_t at,uint8_t* dst,size_t n) {
        auto& s=*static_cast<Source*>(context);
        if (++s.reads>s.limit || at>s.bytes.size() || n>s.bytes.size()-at) return 0;
        std::memcpy(dst,s.bytes.data()+at,n);
        return n;
    }
    VAC4Reader reader() {return {this,bytes.size(),read,0,nullptr,nullptr,0};}
    Handle open(VAC4Playback p={},VAC4Options options={}) {
        auto io=reader();
        VAC4Decoder* d=nullptr;
        auto status=vac4_open_playback(&io,VAC4_STREAM,".build",&options,&p,&d);
        CHECK(status==VAC4_OK && d);
        return Handle(d,vac4_close);
    }
};
VAC4Progress progress(const Handle& h) {
    VAC4Progress p{};
    CHECK(vac4_progress(h.get(),&p)==VAC4_OK);
    return p;
}
std::vector<float> decode(const Handle& h,unsigned channels) {
    VAC4Info info{};
    CHECK(vac4_describe(h.get(),&info)==VAC4_OK && info.channels==channels && info.sample_rate==48000);
    std::vector<float> out(info.frames*channels);
    size_t got=0;
    CHECK(vac4_decode_block(h.get(),out.data(),out.size(),&got)==VAC4_OK && got==info.frames);
    CHECK(std::all_of(out.begin(),out.end(),[](float v){return std::isfinite(v);}));
    CHECK(std::any_of(out.begin(),out.end(),[](float v){return v!=0;}));
    CHECK(progress(h).position==info.frames);
    return out;
}
}

TEST(learned_exact_cuts_and_preview_isolation) {
    for (auto path:{"mono-13","mono-3"}) {
        Source s(path);
        auto truth=decode(s.open(),1);
        VAC4Playback p{};
        p.seek_points=6;
        auto h=s.open(p);
        auto d=h.get();
        CHECK(!progress(h).points_saved && !progress(h).units_decoded);
        VAC4SeekResult preview{};
        CHECK(vac4_seek_fast(d,truth.size()/2,12,&preview)==VAC4_OK);
        CHECK(progress(h).approximate && !progress(h).points_saved);
        CHECK(vac4_reset(d)==VAC4_OK && !progress(h).approximate);
        CHECK(decode(h,1)==truth);
        CHECK(progress(h).points_saved==6);
        // Each anchor stores overlap and previous PCM after 6 units.
        // Frame 17 is in the third anchor. The ready read does no I/O.
        const auto at=path==std::string("mono-13")?17*2048u:27228u;
        size_t before=s.reads,got=9;
        CHECK(vac4_seek(d,at)==VAC4_OK && vac4_prepare(d,512)==VAC4_OK);
        CHECK(s.reads==before && progress(h).cache_hits==1);
        float block[997];
        CHECK(vac4_read_ready(d,block,997,&got)==VAC4_NOT_READY && !got && progress(h).position==at);
        CHECK(vac4_read_ready(d,block,512,&got)==VAC4_OK && got==512 && s.reads==before);
        CHECK(std::equal(block,block+512,truth.begin()+at));
        std::mt19937 rng(9);
        for (unsigned i=0;i<35;++i) {
            const size_t pos=rng()%truth.size();
            CHECK(vac4_seek(d,pos)==VAC4_OK);
            CHECK(vac4_decode_block(d,block,997,&got)==VAC4_OK && got==std::min<size_t>(997,truth.size()-pos));
            CHECK(std::equal(block,block+got,truth.begin()+pos));
            CHECK(std::all_of(block+got,block+997,[](float v){return v==0;}));
        }
        CHECK(vac4_reset(d)==VAC4_OK);
        s.limit=s.reads+1;
        CHECK(vac4_prepare(d,65536)==VAC4_IO && progress(h).position==0);
        CHECK(vac4_read_ready(d,block,997,&got)==VAC4_NOT_READY && !got);
        s.limit=SIZE_MAX;
        CHECK(decode(h,1)==truth);
    }
}

TEST(controls_match_declared_loudness_and_mono_fold) {
    Source s("mono-13");
    auto truth=decode(s.open(),1);
    VAC4Playback p{};
    p.flags=VAC4_LEVEL|VAC4_STEREO;
    p.target_db=-30; // -24 dB programme, -6 dB correction
    auto h=s.open(p);
    CHECK(vac4_active_columns(h.get())==3 && vac4_speaker(h.get(),1)==VAC4_RIGHT);
    auto out=decode(h,2);
    for (unsigned i=0;i<truth.size();++i) {
        CHECK(out[i*2]==out[i*2+1]);
        CHECK(std::abs(out[i*2]-truth[i]*std::sqrt(.5)*.5)<1e-10);
    }
    p.flags=VAC4_DYNAMICS|VAC4_HEADPHONES;
    p.target_db=0;
    CHECK(decode(s.open(p),1)==truth); // no signalled compressor
}

TEST(stable_id_follows_reordered_presentations) {
    Source a("dual"),b("swap");
    VAC4Track tracks[2]{};
    auto r=b.reader();
    size_t count=0;
    CHECK(vac4_catalogue(&r,VAC4_STREAM,tracks,1,&count)==VAC4_OK && count==2);
    CHECK(tracks[0].id==1 && (tracks[0].flags&VAC4_PREVIRTUALIZED) && !tracks[1].flags);
    CHECK(vac4_catalogue(&r,VAC4_STREAM,tracks,2,&count)==VAC4_OK && tracks[1].id==2);
    VAC4Playback p{};
    p.flags=VAC4_BY_ID;
    for (unsigned i=0;i<2;++i) {
        const unsigned n=i?6:2;
        CHECK(decode(a.open({},{i,0,0,0}),n)==decode(b.open(p,{i+1,0,0,0}),n));
    }
    Source c("associated");
    r=c.reader();
    CHECK(vac4_catalogue(&r,VAC4_STREAM,tracks,2,&count)==VAC4_OK && count==1);
    CHECK(tracks[0].flags&VAC4_ASSOCIATED);
    p={};
    p.associated_db=-20;
    CHECK(decode(c.open(),6)!=decode(c.open(p),6));
}

TEST(object_layers_and_speaker_identity) {
    Source s("direct");
    auto r=s.reader();
    VAC4Track t[2]{};
    size_t n=0;
    CHECK(vac4_catalogue(&r,VAC4_STREAM,t,2,&n)==VAC4_OK && n==2);
    CHECK(t[0].objects==2 && t[1].objects==3 && (t[0].flags&VAC4_DIRECT) && (t[0].flags&VAC4_AJOC));
    for (unsigned width:{6,12,16}) {
        VAC4Playback p{};
        p.flags=VAC4_BY_ID;
        p.seek_points=3;
        auto d=s.open(p,{1,width,VAC4_LINEAR_POWER,0});
        CHECK(vac4_active_columns(d.get())==(1u<<width)-1 && vac4_speaker(d.get(),3)==VAC4_LFE);
        auto truth=decode(d,width);
        CHECK(progress(d).points_saved==3);
        CHECK(vac4_seek(d.get(),7777)==VAC4_OK);
        std::vector<float> cut(width*997);
        CHECK(vac4_decode_block(d.get(),cut.data(),cut.size(),&n)==VAC4_OK && n==997);
        CHECK(std::equal(cut.begin(),cut.end(),truth.begin()+7777*width));
        p.flags|=VAC4_LEVEL;
        p.target_db=-30;
        auto quiet=decode(s.open(p,{1,width,VAC4_LINEAR_POWER,0}),width);
        for (size_t i=0;i<truth.size();++i) CHECK(quiet[i]==truth[i]*.5f);
    }
}

TEST(exact_seek_work_at_learned_boundaries) {
    // Read the last 32 samples before each learned boundary, in reverse.
    // The regular rolling checkpoint lies beyond each destination.
    Source s("mono-13");
    auto plain=s.open();
    auto learned=s.open({.seek_points=6});
    const auto truth=decode(plain,1);
    CHECK(decode(learned,1)==truth);
    const auto reads=s.reads;
    auto cut=[&](const Handle& h,unsigned unit) {
        const auto pos=2048*unit-32;
        float pcm[32];
        size_t count=0;
        CHECK(vac4_seek(h.get(),pos)==VAC4_OK && vac4_prepare(h.get(),32)==VAC4_OK);
        CHECK(vac4_read_ready(h.get(),pcm,32,&count)==VAC4_OK && count==32);
        CHECK(std::equal(pcm,pcm+32,truth.begin()+pos));
    };
    for (unsigned i=36;i;i-=6) cut(learned,i);
    CHECK(s.reads==reads && progress(learned).cache_hits==6 && progress(learned).units_decoded==42);
    for (unsigned i=36;i;i-=6) cut(plain,i);
    CHECK(progress(plain).units_decoded==42+126);
}

TEST(exact_cut_survives_a_preview) {
    // A 4096-frame refill ends several packets past its starting point.
    // Returning to that start should need neither a replay nor another read.
    for (auto name:{"mono-3","mono-13"}) {
        Source s(name);
        const auto truth=decode(s.open(),1);
        auto h=s.open();
        const size_t at=truth.size()-6555;
        CHECK(vac4_seek(h.get(),at)==VAC4_OK && vac4_prepare(h.get(),4096)==VAC4_OK);
        VAC4SeekResult preview{};
        CHECK(vac4_seek_fast(h.get(),1027,8,&preview)==VAC4_OK && preview.approximate);
        CHECK(vac4_seek(h.get(),at)==VAC4_OK);
        const auto before=progress(h);
        s.limit=s.reads;
        CHECK(vac4_prepare(h.get(),128)==VAC4_OK);
        float out[128];
        size_t got=0;
        CHECK(vac4_read_ready(h.get(),out,128,&got)==VAC4_OK && got==128);
        CHECK(!std::memcmp(out,truth.data()+at,sizeof(out)));
        CHECK(!progress(h).approximate && progress(h).units_decoded==before.units_decoded);
        CHECK(!progress(h).points_saved && !progress(h).cache_hits);
    }
}

TEST(preview_across_sparse_access_points) {
    Source s("mono-3");
    const size_t bytes=4+256u*s.bytes[2]+s.bytes[3];
    CHECK(bytes*42==s.bytes.size());
    const auto base=s.bytes;
    s.bytes.clear();
    // Leave a gap wider than an index page. Reset at a page boundary,
    // then resume the fractional clock. Unit 517 is another sync.
    for (unsigned k=0;k<552;++k) {
        const unsigned seq=k<256?k+1:k-256;
        const size_t offset=k%42*bytes;
        s.bytes.insert(s.bytes.end(),base.begin()+offset,base.begin()+offset+bytes);
        auto raw=s.bytes.data()+k*bytes+4;
        raw[0]=uint8_t(seq>>4);
        raw[1]=uint8_t((raw[1]&15)|(seq<<4));
        if (k!=0 && k!=256 && k!=517)
            for (unsigned bit:{18,42}) raw[bit/8]&=~(128>>(bit%8));
    }
    auto h=s.open({.seek_points=8});
    auto position=[](uint64_t unit) {
        // Sum the two phase runs on either side of the splice.
        if (unit<=256) return (unit+1)*8008/5-8008/5;
        return 258*8008/5-8008/5+(unit-256)*8008/5-8008/5;
    };
    for (auto [unit,minimum,settled]:{
            std::array<unsigned,3>{517,0,0},{520,8,264},{527,8,10},{518,UINT32_MAX,262},{256,8,0}}) {
        VAC4SeekResult preview{};
        CHECK(vac4_seek_fast(h.get(),position(unit)+27,minimum,&preview)==VAC4_OK);
        CHECK(preview.approximate && preview.settling_frames==settled);
        CHECK(!progress(h).points_saved);
    }
    auto truth=decode(s.open(),1);
    const auto at=position(539)+101;
    CHECK(vac4_seek(h.get(),at)==VAC4_OK && vac4_prepare(h.get(),4096)==VAC4_OK);
    std::vector<float> pcm(4096);
    size_t got=0;
    CHECK(vac4_read_ready(h.get(),pcm.data(),pcm.size(),&got)==VAC4_OK && got==4096);
    CHECK(!std::memcmp(pcm.data(),truth.data()+at,pcm.size()*sizeof(float)));
    CHECK(progress(h).points_saved>0 && progress(h).points_saved<=8);
}

TEST(learned_object_pcm_during_converted_replay) {
    Source s("direct-25");
    VAC4Options render{0,6,0,0};
    const auto truth=decode(s.open({},render),6);
    CHECK(truth.size()==10*1920*6);
    auto h=s.open({.seek_points=2},render);
    auto cut=[&](unsigned pos,unsigned n) {
        CHECK(vac4_seek(h.get(),pos)==VAC4_OK && vac4_prepare(h.get(),n)==VAC4_OK);
        std::vector<float> output(n*6);
        size_t got=0;
        CHECK(vac4_read_ready(h.get(),output.data(),output.size(),&got)==VAC4_OK && got==n);
        CHECK(!std::memcmp(output.data(),truth.data()+pos*6,output.size()*sizeof(float)));
    };
    cut(8*1920+17,2700);
    CHECK(progress(h).points_saved==2);
    VAC4SeekResult preview{};
    CHECK(vac4_seek_fast(h.get(),9500,1,&preview)==VAC4_OK);
    s.limit=s.reads;
    cut(4*1920-128,128);
    CHECK(progress(h).cache_hits==1);
    s.limit=SIZE_MAX;
    cut(4*1920,1701);
}
