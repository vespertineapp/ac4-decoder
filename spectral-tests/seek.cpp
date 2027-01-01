#include "check.hpp"
#include "timeline.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <random>
using namespace test;
namespace {
Data read(const char* name) {
    std::ifstream f(name,std::ios::binary);
    CHECK(f);
    return Data(std::istreambuf_iterator<char>(f),{});
}
void compareRanges(Timeline& file,unsigned channels,uint64_t samples) {
    CHECK(file.length()==samples && file.sampleRate()==48000);
    auto reference=file.prepare(0,unsigned(samples));
    CHECK(reference.width()==channels && reference.data().size()==samples*channels);
    CHECK(std::any_of(reference.data().begin(),reference.data().end(),[](float x){return x!=0;}));
    std::mt19937 random(859);
    for (unsigned k=0;k<16;++k) {
        unsigned pos=k?unsigned(random()%samples):unsigned(samples-11);
        auto a=file.prepare(pos,713);
        auto width=std::min(713u,unsigned(samples-pos));
        CHECK(a.data().size()==width*channels);
        CHECK(std::equal(a.data().begin(),a.data().end(),reference.data().begin()+pos*channels));
        std::vector<float> pcm(813*channels,-6.f);
        CHECK(a.process(pcm)==width);
        CHECK(std::equal(a.data().begin(),a.data().end(),pcm.begin()));
        CHECK(std::all_of(pcm.begin()+width*channels,pcm.end(),[](float x){return x==0;}));
        CHECK(a.process(pcm)==0 && pcm.front()==0);
    }
    CHECK(file.prepare(samples,1).data().empty());
    rejects([&]{file.prepare(samples+1,1);});
    rejects([&]{file.prepare(0,0xffffffffu);});
}
}
TEST(exact_seek_and_trim) {
    auto b=read(".build/books"),q=read(".build/qmf"),x=read(".build/seek-13");
    Timeline linear(x,Music(b));
    auto result=linear.prepare(0,86016);
    auto target=read(".build/seek-expected");
    CHECK(target.size()==result.data().size()*4);
    for (size_t i=0;i<result.data().size();++i) {
        float v;
        std::memcpy(&v,target.data()+4*i,4);
        CHECK(std::abs(result.data()[i]-v)<1e-8);
    }
    Window w;
    w.skip=123;w.drop=617;
    Timeline trimmed(x,Music(b),w);
    compareRanges(trimmed,1,86016-740);
    auto last=trimmed.prepare(81000,5000);
    CHECK(std::equal(last.data().begin(),last.data().end(),result.data().begin()+81123));
    CHECK(trimmed.preroll()<=41);
    w.drop=86016;
    rejects([&]{Timeline invalid(x,Music(b),w);});
    Timeline converted(read(".build/seek-2"),Music(b,q));
    compareRanges(converted,1,42*1920);
    Timeline fractional(read(".build/seek-3"),Music(b,q));
    compareRanges(fractional,1,(43*8008)/5-8008/5);
}
TEST(loss_and_resumption) {
    auto data=read(".build/seek-gap"),books=read(".build/books");
    rejects([&]{Timeline broken(data,Music(books));});
    Window opts;opts.recover=true;
    Timeline repaired(data,Music(books),opts);
    auto all=repaired.prepare(0,28672);
    CHECK(all.concealed()==4096);
    CHECK(all.data().size()==28672 && repaired.length()==28672);
    CHECK(std::all_of(all.data().begin()+4*2048+64,all.data().begin()+6*2048,[](float x){return x==0;}));
    CHECK(all.data()[4*2048]==all.data()[4*2048-1]);
    CHECK(all.data()[6*2048]==0 && all.data()[7*2048]!=0);
    auto cut=repaired.prepare(10000,9000);
    CHECK(cut.concealed()==2288 && std::equal(cut.data().begin(),cut.data().end(),all.data().begin()+10000));
    data=read(".build/seek-13");
    auto units=scanRaw(data);
    auto& bad=units.frames[4];
    auto f=parse(Bytes(data).subspan(bad.offset,bad.size));
    size_t pos=bad.offset+f.streams[0].offset;
    data[pos]=255;data[pos+1]=255;
    Timeline damaged(data,Music(books),opts);
    CHECK(damaged.prepare(0,25000).concealed()==2048);
}
TEST(object_and_program_seek) {
    auto books=read(".build/books"),qmf=read(".build/qmf"),aspx=read(".build/aspx"),cpl=read(".build/acpl");
    auto ajoc=read(".build/ajoc"),oamd=read(".build/oamd"),isf=read(".build/isf");
    Music selected(books,qmf,aspx,cpl);
    selected.selectId(2);
    Timeline channels(read(".build/seek-dual"),std::move(selected));
    compareRanges(channels,6,20*2048);
    for (bool coded:{false,true}) {
        auto raw=read(coded?".build/seek-coded":".build/seek-direct");
        ObjectProgram program(books,qmf,aspx,cpl,ajoc,oamd,isf,0,12);
        Timeline file(std::move(raw),std::move(program));
        compareRanges(file,12,20*2048);
    }
}
TEST(controlled_splice) {
    auto b=read(".build/books");
    auto src=read(".build/splice");
    auto index=scanRaw(src);
    CHECK(index.frames[3].discontinuity && !index.frames[3].sequence && index.frames[3].independent);
    Timeline stream(src,Music(b));
    auto all=stream.prepare(0,9*2048);
    CHECK(!all.concealed() && all.data().size()==9*2048);
    auto expected=read(".build/splice-expected");
    CHECK(expected.size()==6*2048*4);
    for (unsigned i=0;i<6*2048;++i) {
        float v;
        std::memcpy(&v,expected.data()+4*i,4);
        CHECK(std::abs(all.data()[i+3*2048]-v)<1e-8);
    }
    auto cut=stream.prepare(3*2048+77,5050);
    CHECK(std::equal(cut.data().begin(),cut.data().end(),all.data().begin()+3*2048+77));
    Timeline fractional(read(".build/splice-fractional"),Music(b));
    Timeline phase(read(".build/splice-phase"),Music(b));
    auto full=fractional.prepare(0,8100),suffix=phase.prepare(0,5010);
    CHECK(full.data().size()==8008 && suffix.data().size()==(6*8008)/5-(3*8008)/5);
    CHECK(std::equal(suffix.data().begin(),suffix.data().end(),full.data().end()-suffix.data().size()));
}
TEST(initial_dependent_frames) {
    auto b=read(".build/books"),data=read(".build/leading-dependents");
    auto units=scanRaw(data);
    CHECK(!units.frames[0].independent && !units.frames[1].independent && units.frames[2].independent);
    rejects([&]{Timeline strict(data,Music(b));},Error::unsupported);
    Window opts;
    opts.recover=true;
    Timeline repaired(data,Music(b),opts);
    CHECK(repaired.length()==8*2048);
    auto all=repaired.prepare(0,8*2048);
    CHECK(all.concealed()==4096);
    CHECK(std::all_of(all.data().begin(),all.data().begin()+4096,[](float x){return x==0;}));
    CHECK(all.data()[4096]==0 && all.data()[6144]!=0);
    auto cut=repaired.prepare(3911,511);
    CHECK(cut.concealed()==185);
    CHECK(std::equal(cut.data().begin(),cut.data().end(),all.data().begin()+3911));
    data.resize(units.frames[2].offset-4);
    rejects([&]{Timeline none(data,Music(b),opts);});
}
TEST(indexed_seek_bound) {
    auto b=read(".build/books"),q=read(".build/qmf"),a=read(".build/aspx"),c=read(".build/acpl");
    auto verify=[](Timeline& file,unsigned frames,unsigned points) {
        auto report=file.prepare(0,unsigned(file.length()));
        CHECK(report.data().size()==file.length()*file.channelCount());
        const auto ahead=file.buildSeekIndex(points);
        CHECK(ahead==(frames+points)/(points+1)-1);
        for (unsigned i=0;i<frames*2;++i) {
            const auto start=file.length()*((i*19+7)%(frames*2))/(frames*2);
            auto part=file.prepare(start,733);
            CHECK(file.preroll()<=ahead);
            CHECK(std::equal(part.data().begin(),part.data().end(),report.data().begin()+start*file.channelCount()));
        }
        rejects([&]{file.buildSeekIndex(9);},Error::limit);
        CHECK(file.buildSeekIndex(0)==frames-1);
    };
    Timeline fractional(read(".build/seek-3"),Music(b,q));
    verify(fractional,42,5);
    Window recover;
    recover.recover=true;
    Timeline gap(read(".build/seek-gap"),Music(b,q),recover);
    verify(gap,14,7);
    Timeline splice(read(".build/splice"),Music(b,q));
    verify(splice,9,8);
    auto j=read(".build/ajoc"),m=read(".build/oamd"),i=read(".build/isf");
    Timeline objects(read(".build/seek-coded"),ObjectProgram(b,q,a,c,j,m,i,0,6));
    verify(objects,20,3);
}
TEST(switch_at_sample) {
    auto books=read(".build/books"),q=read(".build/qmf"),a=read(".build/aspx"),c=read(".build/acpl");
    auto choice=[&](unsigned id){
        Music d(books,q,a,c);
        d.selectId(id);
        return d;
    };
    Window trims;
    trims.skip=126;trims.drop=73;
    auto bytes=read(".build/seek-dual");
    Timeline t(bytes,choice(1),trims);
    auto length=t.length();
    CHECK(length==40960-199 && t.channelCount()==2);
    CHECK(t.buildSeekIndex(4)==3);
    auto earlier=t.prepare(3001,2000);
    const auto independent=read(".build/dual");
    size_t base=independent.size()-8*12288*4;
    auto check=[&](PreparedPcm& block,unsigned at,unsigned id,unsigned count) {
        const unsigned n=id==1?2:6;
        CHECK(block.width()==n && !block.concealed() && block.data().size()==count*n);
        for (unsigned ch=0;ch<n;++ch) {
            double peak=0,delta=0;
            for (unsigned i=0;i<count;++i) {
                unsigned j=(ch+(id==1?0:2))*12288+at+trims.skip+i-1313;
                float v;
                std::memcpy(&v,independent.data()+base+4*j,4);
                peak=std::max(peak,std::abs(double(v)));
                delta=std::max(delta,std::abs(double(block.data()[n*i+ch])-v));
            }
            CHECK(peak>0 && delta<.004*peak);
        }
    };
    auto six=t.switchAt(choice(2),5001,2467);
    CHECK(t.channelCount()==6 && t.length()==length);
    check(six,5001,2,2467);
    rejects([&]{t.switchAt(choice(99),7468,17);});
    rejects([&]{t.switchAt(choice(1),length+1,17);});
    CHECK(t.channelCount()==6);
    auto still=t.prepare(7468,1337);
    check(still,7468,2,1337);
    auto stereo=t.switchAt(choice(1),8805,2241);
    check(stereo,8805,1,2241);
    auto again=t.prepare(3001,2000);
    CHECK(std::equal(again.data().begin(),again.data().end(),earlier.data().begin()));
    auto tail=t.switchAt(choice(2),length-73,100);
    CHECK(tail.width()==6 && tail.data().size()==73*6);
    auto j=read(".build/ajoc"),m=read(".build/oamd"),i=read(".build/isf");
    auto render=[&](unsigned n){return ObjectProgram(books,q,a,c,j,m,i,0,n);};
    auto raw=read(".build/seek-coded");
    Timeline obj(raw,render(6));
    for (auto n:{12u,16u,6u}) {
        auto block=obj.switchAt(render(n),17045,513);
        Timeline fresh(raw,render(n));
        auto linear=fresh.prepare(0,17558);
        CHECK(block.width()==n && obj.channelCount()==n && block.data().size()==513*n);
        CHECK(std::equal(block.data().begin(),block.data().end(),linear.data().begin()+17045*n));
    }
}

TEST(approximate_entry_respects_splices_and_exact_snapshots) {
    auto src=read(".build/splice");
    auto books=read(".build/books");
    Timeline file(src,Music(books));
    auto expected=file.prepare(0,9*2048);
    file.buildSeekIndex(3);
    auto pos=6*2048+10;
    CHECK(file.startApproximate(pos,UINT32_MAX)==3);
    CHECK(file.prepare(pos,1).width()==1);
    CHECK(file.startApproximate(pos,0)==0);
    file.prepare(pos,123);
    file.endApproximate();
    auto exact=file.prepare(pos,123);
    CHECK(std::equal(exact.data().begin(),exact.data().end(),expected.data().begin()+pos));
}

TEST(memory_seek_starts_at_a_known_splice) {
    auto b=read(".build/books"),q=read(".build/qmf");
    auto bytes=read(".build/splice-fractional");
    Timeline continuous(bytes,Music(b,q)),cold(bytes,Music(b,q));
    auto pcm=continuous.prepare(0,8008);
    // Sequence 1 and 2 occupy 3,203 samples. Counter zero inherits phase 3.
    const unsigned at=3203+1602+9;
    auto cut=cold.prepare(at,1700);
    CHECK(cut.data().size()==1700);
    CHECK(!std::memcmp(cut.data().data(),pcm.data().data()+at,1700*sizeof(float)));
    CHECK(cold.preroll()==1);
}

TEST(interrupted_index_retires_discarded_audio) {
    auto b=read(".build/books"),q=read(".build/qmf"),bytes=read(".build/seek-3");
    struct Input {
        const Data& data;
        unsigned budget=UINT32_MAX;
    } input{bytes};
    VAC4Reader reader{};
    reader.context=&input;
    reader.size=bytes.size();
    reader.read_at=[](void* context,uint64_t at,uint8_t* dst,size_t size)->size_t {
        auto& source=*static_cast<Input*>(context);
        if (!source.budget || at>source.data.size() || size>source.data.size()-at) return 0;
        --source.budget;
        std::memcpy(dst,source.data.data()+at,size);
        return size;
    };
    Timeline file(reader,Music(b,q),{});
    input.budget=3;
    try {
        file.buildSeekIndex(1);
        CHECK(false);
    } catch (VAC4Status rc) { CHECK(rc==VAC4_IO); }
    input.budget=UINT32_MAX;
    // The last discarded unit before the failed read started at sample 3203.
    auto cut=file.prepare(3240,512);
    auto truth=Timeline(bytes,Music(b,q)).prepare(0,4000);
    CHECK(cut.data().size()==512);
    CHECK(!std::memcmp(cut.data().data(),truth.data().data()+3240,512*sizeof(float)));
}
