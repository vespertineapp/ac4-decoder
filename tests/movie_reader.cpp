#include "movie_reader_fixture.hpp"
using namespace test;

TEST(movie_reader_sparse_media_and_clocks) {
    for (bool fixed:{false,true}) for (unsigned rate:{3,13}) {
        MovieProbe p{fixture(true,fixed,rate)};
        auto original=movie(p.bytes);
        p.sparseMedia();
        auto actual=movieReader(p.reader());
        CHECK(!p.escaped && actual.samples.size()==3 && actual.timescale==original.timescale);
        for (size_t i=0;i<3;++i) {
            auto& s=actual.samples[i];
            CHECK(s.offset==original.samples[i].offset+p.gap && s.size==original.samples[i].size);
            CHECK(s.sequence==i && s.phase==i && s.independent==(i!=1) && !s.sourceChange);
            CHECK(s.samples==(rate==3?(i+1)*8008/5-i*8008/5:2048));
        }
        // ftyp and mdat headers, the complete moov and three 24-bit clocks.
        CHECK(p.transferred==8+16+(p.bytes.size()-field(p.bytes,"moov",-4))+9);
        auto calls=p.calls;
        for (size_t i=0;i<calls;++i) {
            p.calls=0;
            p.shortRead=i;
            try {movieReader(p.reader());CHECK(false);}
            catch (VAC4Status code) {CHECK(code==VAC4_IO);}
        }
    }
}

TEST(movie_reader_validation) {
    MovieProbe p{fixture()};
    for (size_t n=1;n<p.bytes.size();++n) {
        auto r=p.reader();
        r.size=n;
        rejects([&]{movieReader(r);});
    }
    CHECK(!p.escaped);
    auto r=p.reader();
    r.sample_count=1;
    rejects([&]{movieReader(r);});
    r=p.reader();r.dac4=p.bytes.data();r.dac4_bytes=1;
    rejects([&]{movieReader(r);});
    set(p.bytes,"stss",16,2);
    rejects([&]{movieReader(p.reader());},Error::syncConflict);
    CHECK(movieReader(p.reader(),SyncPolicy::fromToc).repaired==2);
    set(p.bytes,"stts",16,234);
    rejects([&]{movieReader(p.reader(),SyncPolicy::fromToc);},Error::container);
    p.bytes=fixture();
    set(p.bytes,"stco",12,0);
    rejects([&]{movieReader(p.reader());},Error::container);
    p.bytes=fixture();
    set(p.bytes,"stsz",16,2);
    rejects([&]{movieReader(p.reader());},Error::truncated);
    p.bytes=fixture();
    set(p.bytes,"url ",4,0);
    rejects([&]{movieReader(p.reader());},Error::unsupported);
    p.bytes=fixture();
    auto extra=box("free",Data(140000));
    p.bytes.insert(p.bytes.end(),extra.begin(),extra.end());
    set(p.bytes,"moov",-4,0); // last box extends through EOF
    CHECK(movieReader(p.reader()).samples.size()==3 && p.largest==65536);
    // Never allocate a declared 64+ MiB box or read past a 64-bit file end.
    p.bytes=box("moov",{},true);
    p.split=p.bytes.size();
    p.gap=(64u<<20)+1;
    set(p.bytes,"moov",8,unsigned(p.split+p.gap));
    rejects([&]{movieReader(p.reader());},Error::limit);
    CHECK(!p.escaped);
    p.bytes=join({box("free",{}),box("mdat",{},true)});
    p.split=p.bytes.size();
    p.gap=UINT64_MAX-p.split;
    set(p.bytes,"mdat",4,UINT32_MAX);
    set(p.bytes,"mdat",8,UINT32_MAX);
    rejects([&]{movieReader(p.reader());},Error::truncated);
    CHECK(!p.escaped);
}

TEST(movie_reader_fragment_budget) {
    // Five individually legal, sparse metadata bodies exceed the combined
    // budget. The directory walk must stop before requesting any body.
    constexpr unsigned stride=(64u<<20)+8;
    VAC4Reader r{};
    r.size=5ull*stride;
    r.read_at=[](void*,uint64_t at,uint8_t* dst,size_t n)->size_t {
        if (at%stride || n!=8) return 0;
        const uint8_t h[]={4,0,0,8,'m','o','o','f'};
        std::memcpy(dst,h,n);
        return n;
    };
    rejects([&]{movieReader(r);},Error::limit);
}

namespace {
Data compactSizes(unsigned width,Data file=fixture()) {
    Writer packed;
    for (const auto& s:movie(file).samples) packed.put(width,s.size);
    auto compact=box("stz2",join({words({0,width,3}),packed.data}));
    auto pos=field(file,"stsz",-4);
    auto next=field(file,"stsc",-4);
    file.erase(file.begin()+pos,file.begin()+next);
    file.insert(file.begin()+pos,compact.begin(),compact.end());
    for (auto name:{"moov","trak","mdia","minf","stbl"})
        set(file,name,-4,unsigned(file.size()-field(file,name,-4)));
    return file;
}
}
TEST(movie_compact_sizes) {
    for (auto width:{4u,8u,16u}) {
        MovieProbe p{compactSizes(width)};
        auto m=movieReader(p.reader());
        auto regular=movie(fixture());
        CHECK(m.samples.size()==3 && movie(p.bytes).samples.size()==3);
        for (size_t i=0;i<3;++i) {
            CHECK(m.samples[i].size==regular.samples[i].size);
            CHECK(m.samples[i].offset==regular.samples[i].offset);
        }
        auto good=p.bytes;
        for (auto bad:{0u,12u,32u,width+256}) {
            set(p.bytes,"stz2",8,bad);
            rejects([&]{movieReader(p.reader());});
        }
        p.bytes=good;
        set(p.bytes,"stz2",12,1000001);
        rejects([&]{movieReader(p.reader());},Error::limit);
        p.bytes=good;
        p.bytes.at(field(good,"stz2",16))=0;
        p.bytes.at(field(good,"stz2",17))=0;
        rejects([&]{movieReader(p.reader());},Error::container);
        if (width==4) {
            p.bytes=good;
            p.bytes.at(field(good,"stz2",17))|=1;
            rejects([&]{movieReader(p.reader());},Error::container);
        }
    }
    std::array<Data,3> frames;
    for (unsigned i=0;i<frames.size();++i) {
        Writer w;
        w.prefix(0,13,i+1,0);
        frames[i]=w.finish({257u+700*i});
    }
    MovieProbe p{compactSizes(16,editedMono(frames))};
    p.sparseMedia();
    auto m=movieReader(p.reader());
    CHECK(m.samples.size()==3 && m.samples[2].size==frames[2].size());
    CHECK(m.samples[2].offset==p.split+p.gap+frames[0].size()+frames[1].size());
}
