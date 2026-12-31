#include "check.hpp"
#include "music.hpp"
#include "payload.hpp"
#include <cmath>
#include <fstream>
using namespace test;
TEST(multiplied_playback) {
    auto table=[](const char* path) {
        std::ifstream f(path,std::ios::binary);
        CHECK(f);
        return Data(std::istreambuf_iterator<char>(f),{});
    };
    Music seed(table(".build/books"),table(".build/qmf"),table(".build/aspx"));
    auto md=table(".build/metadata");
    std::ifstream f(".build/fast-controls",std::ios::binary);
    auto word=[&](){
        uint16_t n;
        CHECK(f.read(reinterpret_cast<char*>(&n),2));
        return unsigned(n);
    };
    auto frame=[&]() {
        Data raw(word());
        CHECK(f.read(reinterpret_cast<char*>(raw.data()),raw.size()));
        return raw;
    };
    unsigned seedValue=316;
    for (unsigned example=0;example<11;++example) {
        unsigned count=word(),n=word(),total=count*n;
        CHECK((count==2 || count==4) && total<=2048);
        std::vector<float> expected(6*total);
        CHECK(f.read(reinterpret_cast<char*>(expected.data()),4*expected.size()));
        for (unsigned multi=0;multi<2;++multi) {
            std::vector<Data> packets;
            for (unsigned j=0;j<6;++j) packets.push_back(frame());
            auto toc=parse(packets.front());
            CHECK(toc.presentations[0].factor==count && toc.groups[0].audio.size()==1+multi);
            for (unsigned mode=0;mode<3;++mode) {
                Music player(seed);
                PlaybackOptions opt;
                if (mode==1) opt.target=-30;
                if (mode==2) opt.dynamics=true;
                player.configure(md,opt);
                std::vector<float> pcm;
                for (auto& bytes:packets) {
                    auto output=player.decode(bytes);
                    CHECK(player.presentation().factor==count && output.size()==total);
                    CHECK(player.metadata().level.dialnorm==-24);
                    pcm.insert(pcm.end(),output.begin(),output.end());
                }
                double peak=0,delta=0;
                const auto delay=n*(n>=768?2:4)-n/2+481;
                for (unsigned i=4*total;i<6*total;++i) {
                    double y=expected[i-delay]*(mode?.5:1.);
                    peak=std::max(peak,std::abs(y));
                    delta=std::max(delta,std::abs(y-pcm[i]));
                }
                CHECK(peak>0 && delta<peak*.006);
            }
        }
        auto bytes=frame();
        const auto header=parse(bytes);
        const auto& pres=header.presentations.front();
        CHECK(pres.factor==count && pres.metadata);
        const auto& g=header.groups.front();
        const auto source=header.streams[*pres.metadata];
        auto program=Bytes(bytes).subspan(source.offset,source.size);
        PlaybackOptions opt;
        opt.dynamics=true;
        Playback controls(md,opt);
        const auto slots=n/64;
        auto probe=[&](Bytes bits) {
            try {
                Playback player(md,opt);
                const auto part=header.streams[*g.audio.front().index];
                auto data=Bytes(bytes).subspan(part.offset,part.size);
                player.submit(data.subspan(split(data).metadata.offset),bits,pres,g,slots,true,true);
                CHECK(player.current().end<=bits.size()*8);
            } catch (Error) {}
        };
        for (unsigned i=0;i<program.size();++i) probe(program.first(i));
        for (unsigned i=0;i<program.size()*8;++i) {
            Data edited(program.begin(),program.end());
            edited[i/8]^=128>>(i%8);
            probe(edited);
        }
        for (unsigned i=0;i<64;++i) {
            Data random(i);
            for (auto& v:random) v=(seedValue=1664525*seedValue+1013904223)>>24;
            probe(random);
        }
        for (unsigned unit=0;unit<count;++unit) {
            auto part=header.streams[*g.audio.front().index+unit];
            auto data=Bytes(bytes).subspan(part.offset,part.size);
            auto audio=data.subspan(split(data).metadata.offset);
            if (!unit) rejects([&]{controls.submit(audio,program,pres,g,slots,true,true,1);});
            controls.submit(audio,program,pres,g,slots,true,true,unit);
            std::vector<QmfFrame> q(1);
            for (auto& t:q[0]) t.fill(1.);
            controls.apply(q,slots,0,48000,0,false);
            for (unsigned t=0;t<slots;++t) {
                const auto index=(unit*slots+t)/(total==1920?5:4);
                for (auto sample:q[0][t])
                    CHECK(std::abs(sample-std::exp2((double(index)-6.)/6.))<1e-12);
            }
        }
    }
    CHECK(f.peek()==EOF);
}
