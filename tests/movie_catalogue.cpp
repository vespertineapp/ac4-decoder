#include "movie_reader_fixture.hpp"
using namespace test;

TEST(movie_reader_catalogue_above_4_gib) {
    std::array<Data,3> frames;
    for (unsigned i=0;i<frames.size();++i) {
        Writer w;
        w.prefix(0,13,i+1,1);
        w.put(1,1);w.put(5,0);w.put(10,0); // one legacy presentation, empty EMDF
        w.put(3,0); // mono, native clock, no bitrate
        w.put(1,1);w.put(3,0);w.put(2,2);w.put(6,2);w.put(16,0x656e); // en
        w.put(1,1);w.put(2,0);w.put(2,0);
        frames[i]=w.finish({1024});
    }
    MovieProbe p{editedMono(frames)};
    auto memory=movie(p.bytes);
    CHECK(memory.edits.size()==4 && memory.samples.size()==3);
    p.sparseMedia();
    auto r=p.reader();
    VAC4Track t{};
    size_t count=0;
    CHECK(vac4_catalogue(&r,VAC4_MP4,&t,1,&count)==VAC4_OK);
    CHECK(count==1 && t.index==0 && t.version==0 && t.groups==1);
    CHECK((t.flags&VAC4_ENABLED) && (t.flags&VAC4_CHANNELS));
    CHECK(std::string_view(t.language)=="en");
    const auto headers=8+16+(p.bytes.size()-field(p.bytes,"moov",-4));
    CHECK(!p.escaped && p.transferred<=headers+3+parse(frames[0]).tocBytes);
    // Invalid later data can prevent playback without hiding the first
    // presentation. A mismatched first clock still fails the probe.
    p.bytes.at(memory.samples[1].offset)|=0xc0;
    CHECK(vac4_catalogue(&r,VAC4_MP4,&t,1,&count)==VAC4_OK && count==1);
    rejects([&]{movieReader(r);});
    p.bytes.at(memory.samples[0].offset+2)^=0x40;
    CHECK(vac4_catalogue(&r,VAC4_MP4,&t,1,&count)==VAC4_CONTAINER && !count);
    p.shortRead=p.calls;
    CHECK(vac4_catalogue(&r,VAC4_MP4,&t,1,&count)==VAC4_IO);
}

TEST(sync_catalogue_uses_only_first_toc_and_skips_id3) {
    Writer w;
    w.prefix(0,13,1,1);
    w.put(1,1);w.put(5,0);w.put(10,0);
    w.put(3,0);w.put(1,0);w.put(1,1);w.put(2,0);w.put(2,0);
    auto first=w.finish({1024});
    Data tagged={'I','D','3',4,0,16,0,0,0,3, 0,0,0, '3','D','I',4,0,16,0,0,0,3,
                 0xac,0x40,0xff,0xff,0,uint8_t(first.size()>>8),uint8_t(first.size())};
    const auto prefix=tagged.size();
    tagged.insert(tagged.end(),first.begin(),first.end());
    MovieProbe source{tagged};
    auto r=source.reader();
    VAC4Track row{};
    size_t count=0;
    CHECK(vac4_catalogue(&r,VAC4_STREAM,&row,1,&count)==VAC4_OK);
    CHECK(count==1 && row.groups==1 && (row.flags&VAC4_CHANNELS));
    CHECK(source.transferred==prefix-3+parse(first).tocBytes);
    for (unsigned n=1;n<tagged.size();++n) {
        r.size=n;
        CHECK(vac4_catalogue(&r,VAC4_STREAM,&row,1,&count)!=VAC4_OK && !count);
    }
    r.size=tagged.size();
    source.bytes[13]='X';
    CHECK(vac4_catalogue(&r,VAC4_STREAM,&row,1,&count)==VAC4_MALFORMED && !count);
    CHECK(!source.escaped);
}
