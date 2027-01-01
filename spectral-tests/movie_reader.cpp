#include "movie_reader_fixture.hpp"
#include <fstream>
#include <memory>

using namespace test;
namespace {
using Handle=std::unique_ptr<VAC4Decoder,decltype(&vac4_close)>;
std::vector<float> whole(VAC4Decoder* d,size_t frames) {
    VAC4Info info{};
    CHECK(vac4_describe(d,&info)==VAC4_OK && info.frames==frames);
    CHECK(info.sample_rate==48000 && info.channels==1 && vac4_speaker(d,0)==VAC4_CENTER);
    std::vector<float> pcm(frames);
    size_t got=0;
    CHECK(vac4_decode_block(d,pcm.data(),pcm.size(),&got)==VAC4_OK && got==frames);
    return pcm;
}
}
TEST(movie_reader_pcm_edits_and_seeks) {
#ifdef STAGEWEFT_OFFLINE_PLAYER
    std::ifstream file(".build/mono-13",std::ios::binary);
#else
    std::ifstream file(".build/seek-13",std::ios::binary);
#endif
    CHECK(file);
    Data raw(std::istreambuf_iterator<char>(file),{});
    std::array<Data,3> units;
    size_t pos=0;
    for (auto& u:units) {
        auto frame=ac4::sync(Bytes(raw).subspan(pos));
        u.assign(raw.begin()+pos+frame.header,raw.begin()+pos+frame.header+frame.length);
        pos+=frame.total;
    }
    VAC4Decoder* d=nullptr;
    CHECK(vac4_open(raw.data(),pos,".build",nullptr,&d)==VAC4_OK);
    Handle original(d,vac4_close);
    auto pcm=whole(original.get(),6144);
    std::vector<float> expected(128,0.f);
    expected.insert(expected.end(),pcm.begin()+2300,pcm.begin()+5134);
    expected.insert(expected.end(),pcm.begin()+1300,pcm.begin()+3030);
    expected.insert(expected.end(),pcm.begin()+3333,pcm.begin()+5363);
    CHECK(expected.size()==6722 && std::any_of(expected.begin(),expected.end(),[](float x){return x!=0;}));
    for (bool fragmented:{false,true}) {
        MovieProbe p{editedMono(units)};
        if (fragmented) {
            p.bytes=fragmentInit(p.bytes,true);
            for (unsigned i=0;i<units.size();++i) {
                auto tfhd=box("tfhd",words({0x20000,9}));
                auto tfdt=box("tfdt",words({0,i*2048}));
                auto trun=box("trun",words({0x205,1,0,0,unsigned(units[i].size())}));
                auto traf=box("traf",join({tfhd,tfdt,trun}));
                auto moof=box("moof",join({box("mfhd",words({0,i+1})),traf}),i==1);
                set(moof,"trun",12,unsigned(moof.size()+8));
                p.bytes=join({p.bytes,moof,box("mdat",units[i])});
            }
        }
        CHECK(vac4_open(p.bytes.data(),p.bytes.size(),".build",nullptr,&d)==VAC4_OK);
        Handle memory(d,vac4_close);
        CHECK(whole(memory.get(),expected.size())==expected);
        if (fragmented) p.sparsePrefix();
        else p.sparseMedia();
        auto reader=p.reader();
        CHECK(vac4_open_mp4_reader(&reader,".build",nullptr,&d)==VAC4_OK);
        Handle sparse(d,vac4_close);
        p.shortRead=p.calls; // fail the first payload, then replay from a clean state
        float out[571]={1};
        size_t got=0;
        CHECK(vac4_decode_block(d,out,571,&got)==VAC4_IO && !got && out[0]==0);
        CHECK(whole(d,expected.size())==expected);
        for (unsigned start:{121u,4423u,2468u,0u,6701u,1324u}) {
            CHECK(vac4_seek(d,start)==VAC4_OK && vac4_prepare(d,571)==VAC4_OK);
            auto calls=p.calls;
            CHECK(vac4_read_ready(d,out,571,&got)==VAC4_OK && p.calls==calls);
            CHECK(got==std::min<size_t>(571,expected.size()-start));
            CHECK(std::equal(out,out+got,expected.begin()+start));
            CHECK(std::all_of(out+got,out+571,[](float x){return x==0;}));
        }
        CHECK(!p.escaped);
    }
}
