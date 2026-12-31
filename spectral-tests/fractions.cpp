#include "check.hpp"
#include "timeline.hpp"
#include <algorithm>
#include <fstream>
#include <random>
using namespace test;
TEST(fractional_transport) {
    auto read=[](std::string name) {
        std::ifstream f(".build/"+name,std::ios::binary);
        CHECK(f);return Data(std::istreambuf_iterator<char>(f),{});
    };
    auto b=read("books"),q=read("qmf"),a=read("aspx"),c=read("acpl");
    auto j=read("ajoc"),o=read("oamd"),i=read("isf");
    auto decoder=[&](unsigned kind)->Timeline::Decoder {
        if (!kind) return Music(b,q,a,c);
        return ObjectProgram(b,q,a,c,j,o,i,0,6);
    };
    for (unsigned k=5;k<=12;++k) for (unsigned count:{2,4}) {
        if (k<10 && count==4) continue;
        for (unsigned kind=0;kind<(k==7?3u:1u);++kind) {
            auto data=[&](unsigned r,unsigned n) {
                return read("frac-"+std::to_string(r)+"-"+std::to_string(n)+"-"+std::to_string(kind));
            };
            auto target=k<10?k-5:k-(count==2?3:8);
            Timeline ref(data(target,1),decoder(kind));
            auto bytes=data(k,count);
            Timeline file(bytes,decoder(kind));
            auto duration=6*(target<5?48000.:24000.)/(target==0?24000./1001:target==1?24:
                          target==2 || target==7?25:target==3 || target==8?30000./1001:30);
            CHECK(file.length()==uint64_t(duration+.0001) && file.length()==ref.length());
            auto x=ref.prepare(0,14000),y=file.prepare(0,14000);
            CHECK(std::equal(x.data().begin(),x.data().end(),y.data().begin(),y.data().end()));
            CHECK(std::any_of(y.data().begin(),y.data().end(),[](float x){return x!=0;}));
            auto middle=file.prepare(1685,1911);
            CHECK(std::equal(middle.data().begin(),middle.data().end(),x.data().begin()+1685*file.channelCount()));
            bytes.pop_back();
            rejects([&]{Timeline bad(bytes,decoder(kind));});
        }
    }
}
TEST(fraction_damage) {
    auto load=[](const char* file) {
        std::ifstream f(file,std::ios::binary);
        CHECK(f);
        return Data(std::istreambuf_iterator<char>(f),{});
    };
    auto b=load(".build/books"),q=load(".build/qmf"),x=load(".build/aspx");
    auto full=load(".build/frac-11-4-0");
    auto index=scanRaw(full);
    CHECK(index.frames.size()==24);
    full.resize(index.frames[3].offset+index.frames[3].size);
    Music seed(b,q,x);
    for (size_t i=0;i<full.size();++i) {
        auto d=full;
        d.resize(i);
        rejects([&]{Timeline cut(d,seed);});
    }
    std::mt19937 rng(724);
    for (unsigned k=0;k<full.size()*8+64;++k) {
        auto d=full;
        if (k<full.size()*8) d[k/8]^=128>>(k%8);
        else for (auto& byte:d) byte=uint8_t(rng());
        try {Timeline changed(std::move(d),seed);} catch (Error) {}
    }
}

TEST(fraction_route_changes) {
    auto load=[](std::string name) {
        std::ifstream f(".build/"+name,std::ios::binary);
        CHECK(f);
        return Data(std::istreambuf_iterator<char>(f),{});
    };
    Music seed(load("books"),load("qmf"),load("aspx"));
    for (unsigned n:{2,4}) for (auto name:{"mode","index","alternative","clock","id"}) {
        auto bytes=load("route-"+std::to_string(n)+"-"+name);
        auto inspected=scanRaw(bytes);
        CHECK(inspected.frames.size()==n);
        rejects([&]{
            Timeline changed(bytes,seed);
            (void)changed.prepare(0,4);
        });
    }
}
TEST(fragment_loss_and_exact_seek) {
    auto load=[](std::string name) {
        std::ifstream f(".build/"+name,std::ios::binary);
        CHECK(f);
        return Data(std::istreambuf_iterator<char>(f),{});
    };
    auto b=load("books"),q=load("qmf"),a=load("aspx"),c=load("acpl");
    auto j=load("ajoc"),o=load("oamd"),i=load("isf");
    Window w;
    w.recover=true;
    unsigned cases=0;
    for (unsigned rate=5;rate<=12;++rate) for (unsigned n:{2,4}) {
        if (n==4 && rate<10) continue;
        unsigned perSecond=rate<7?48:rate==7?50:rate<10?60:rate==10?100:120;
        auto samples=[&](unsigned at) {
            return at*n*(rate==5 || rate==8 || rate==11?48048:48000)/perSecond;
        };
        for (unsigned kind=0;kind<(rate==7?3u:1u);++kind) {
            auto decoder=[&]()->Timeline::Decoder {
                if (!kind) return Music(b,q,a,c);
                return ObjectProgram(b,q,a,c,j,o,i,0,6);
            };
            auto src=load("frac-"+std::to_string(rate)+"-"+std::to_string(n)+"-"+std::to_string(kind));
            const auto index=scanRaw(src);
            for (unsigned part=0;part<n;++part) {
                auto data=src;
                auto item=index.frames[2*n+part];
                data.erase(data.begin()+item.offset-4,data.begin()+item.offset+item.size);
                rejects([&]{Timeline invalid(data,decoder());});
                Timeline file(data,decoder(),w);
                CHECK(file.length()==samples(6));
                auto width=file.channelCount();
                auto result=file.prepare(0,samples(6));
                const auto begin=samples(2),end=samples(3);
                CHECK(result.concealed()==end-begin);
                auto pcm=result.data();
                CHECK(pcm.size()==samples(6)*width);
                for (unsigned k=0;k<width;++k) CHECK(pcm[begin*width+k]==pcm[(begin-1)*width+k]);
                CHECK(std::all_of(pcm.begin()+(begin+64)*width,pcm.begin()+(end+1)*width,
                                  [](float v){return v==0;}));
                CHECK(std::any_of(pcm.begin()+samples(5)*width,pcm.end(),[](float v){return v!=0;}));
                CHECK(file.buildSeekIndex(2)==1);
                auto cut=file.prepare(end-83,197);
                CHECK(cut.concealed()==83 && std::equal(cut.data().begin(),cut.data().end(),
                                                       pcm.begin()+(end-83)*width));
                ++cases;
            }
        }
    }
    CHECK(cases==32);
}
TEST(whole_group_loss) {
    auto load=[](std::string name) {
        std::ifstream f(".build/"+name,std::ios::binary);
        CHECK(f);
        return Data(std::istreambuf_iterator<char>(f),{});
    };
    Music seed(load("books"),load("qmf"),load("aspx"));
    Window w;
    w.recover=true;
    const auto source=load("frac-11-4-0");
    auto units=scanRaw(source).frames;
    for (auto [start,count]:{std::pair{2u,1u},{8u,4u},{7u,6u},{4u,15u}}) {
        auto data=source;
        data.erase(data.begin()+units[start].offset-4,data.begin()+units[start+count].offset-4);
        Timeline file(data,seed,w);
        const unsigned first=(start/4)*8008/5,last=((start+count+3)/4)*8008/5;
        auto result=file.prepare(0,10000);
        CHECK(file.length()==6*8008/5 && result.concealed()==last-first);
        if (first==0) CHECK(std::all_of(result.data().begin(),result.data().begin()+last,
                                       [](float x){return x==0;}));
        CHECK(file.prepare(first,last-first).concealed()==last-first);
        CHECK(file.prepare(last,127).concealed()==0);
    }
}
