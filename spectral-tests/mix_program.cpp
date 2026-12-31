#include "check.hpp"
#include "music.hpp"
#include "mix.hpp"
#include <cmath>
#include <fstream>
#include <random>
using namespace test;
TEST(main_and_second_group) {
    auto load=[](const char* path) {
        std::ifstream f(path,std::ios::binary);
        return Data(std::istreambuf_iterator<char>(f),{});
    };
    auto b=load(".build/books"),q=load(".build/qmf"),a=load(".build/aspx");
    std::ifstream f(".build/mix-program",std::ios::binary);
    std::vector<double> wave(10240);
    f.seekg(-std::streamoff(wave.size()*8),std::ios::end);
    CHECK(f.read(reinterpret_cast<char*>(wave.data()),wave.size()*8));
    f.seekg(0);
    for (unsigned n:{2,6}) for (bool assoc:{false,true}) for (unsigned angle:{0,10,20,120,220}) {
        Music m(b,q,a);
        std::vector<float> out;
        for (unsigned i=0;i<5;++i) {
            uint16_t size{};
            CHECK(f.read(reinterpret_cast<char*>(&size),2));
            Data raw(size);
            CHECK(f.read(reinterpret_cast<char*>(raw.data()),size));
            out=m.decode(raw);
            CHECK(m.channelCount()==n && out.size()==n*2048);
        }
        std::vector<double> line(n+1);
        CHECK(f.read(reinterpret_cast<char*>(line.data()),(n+1)*8));
        for (unsigned c=0;c<n;++c) {
            double pan=0;
            if (angle==20) pan=c==1;
            else if (angle==220) pan=c==0;
            else if (n==2) pan=angle==10?(c?std::sin(3*std::numbers::pi/8):std::cos(3*std::numbers::pi/8)):std::sqrt(.5);
            else if (angle==0) pan=c==2;
            else if (angle==10) pan=(c==2 || c==1)?std::sqrt(.5):0;
            else pan=(c==3 || c==4)?std::sqrt(.5):0;
            double db=-6-(assoc?(c<2?9:3):0);
            double expected=(line[c]*std::pow(10.,db/20)+pan*line[n]*std::pow(10.,-.15))/2;
            double delta=0,peak=0;
            for (unsigned j=0;j<2048;++j) {
                double y=wave[8192+j-1313]*expected;
                delta=std::max(delta,std::abs(out[j*n+c]-y));
                peak=std::max(peak,std::abs(y));
            }
            CHECK(delta<peak*.005+1e-12);
        }
    }
}
TEST(group_metadata_edges) {
    Writer p;
    p.put(15,0);p.put(2,2);p.put(6,0);p.put(6,63);
    p.put(1,1);
    for (unsigned code:{255,20,0,239}) {p.put(1,1);p.put(8,code);}
    const auto program=presentationMetadata(p.data,1,{},2);
    CHECK(program.groupGains && (*program.groupGains)[0]==1 && (*program.groupGains)[1]==0);
    CHECK(!program.scaleMain && program.scaleFront==1 && program.associatedPan==239);
    CHECK(std::abs(program.scaleCenter-std::pow(10.,-6./20))<1e-14);
    Writer a;
    a.put(4,5);a.put(8,220);a.put(8,20);a.put(13,0);
    const auto dialogue=audioMetadata(a.data,1,1);
    CHECK(dialogue.dialoguePan[0]==220 && dialogue.dialoguePan[1]==20);
    std::mt19937 rng(102);
    for (bool assoc:{false,true}) {
        auto input=assoc?p.data:a.data;
        auto parse=[&](Bytes b) {
            return assoc?presentationMetadata(b,1,{},2):audioMetadata(b,1,1);
        };
        auto attempt=[&](Bytes b) {
            try {CHECK(parse(b).end<=8*b.size());} catch (Error) {}
        };
        for (unsigned n=0;n<input.size();++n) rejects([&]{parse(Bytes(input).first(n));});
        for (unsigned n=0;n<input.size()*8;++n) {
            auto corrupt=input;
            corrupt[n/8]^=128>>(n%8);
            attempt(corrupt);
        }
        for (unsigned j=0;j<3000;++j) {
            Data random(rng()%80);
            for (auto& x:random) x=rng();
            attempt(random);
        }
    }
}
TEST(mix_program_damage) {
    auto load=[](const char* name) {
        std::ifstream input(name,std::ios::binary);
        return Data(std::istreambuf_iterator<char>(input),{});
    };
    auto b=load(".build/books"),q=load(".build/qmf"),a=load(".build/aspx");
    Music initial(b,q,a);
    std::ifstream f(".build/mix-program",std::ios::binary);
    uint16_t size{};
    CHECK(f.read(reinterpret_cast<char*>(&size),2));
    Data raw(size);
    CHECK(f.read(reinterpret_cast<char*>(raw.data()),size));
    auto probe=[&](Bytes x) {
        try {
            Music music(initial);
            auto out=music.decode(x);
            CHECK(out.size() && out.size()%music.channelCount()==0);
            for (float sample:out) CHECK(std::isfinite(sample));
        } catch (Error) {}
    };
    for (unsigned i=0;i<size;++i) probe(Bytes(raw).first(i));
    for (unsigned i=0;i<size*8u;++i) {
        auto corrupt=raw;
        corrupt[i/8]^=128>>(i%8);
        probe(corrupt);
    }
    std::mt19937 seed(79);
    for (unsigned j=0;j<1000;++j) {
        Data bytes(seed()%160);
        for (auto& x:bytes) x=seed();
        probe(bytes);
    }
}

TEST(reserved_dialogue_positions) {
    for (unsigned n=0;n<256;++n) {
        Writer w;
        w.put(4,5);w.put(8,n);w.put(8,30);w.put(13,0);
        if (n>=240) rejects([&]{audioMetadata(w.data,1,1);},Error::dialogueAngle);
        else CHECK(audioMetadata(w.data,1,1).dialoguePan[0]==n);
        auto parse=[](Bytes data){return audioMetadata(data,1,1,{},false,true,true);};
        auto result=parse(w.data);
        CHECK(result.dialoguePan[0]==(n>=240?220:n) && result.dialoguePan[1]==30);
        CHECK(result.defaultedPans==unsigned(n>=240));
        for (unsigned i=0;i<w.data.size();++i) rejects([&]{parse(Bytes(w.data).first(i));});
        for (unsigned i=0;i<w.count;++i) {
            Data d=w.data;
            d[i/8]^=128>>(i%8);
            try {CHECK(parse(d).end<=8*d.size());} catch (Error) {}
        }
    }
    std::mt19937 rng(4812);
    for (unsigned j=0;j<1000;++j) {
        Data bytes(rng()%144);
        for (auto& x:bytes) x=rng();
        try {CHECK(audioMetadata(bytes,j%2,1,{},false,true,true).defaultedPans<=2);} catch (Error) {}
    }
}
TEST(rear_channels_in_immersive_program) {
    auto table=[](std::string name) {
        std::ifstream f(".build/"+name,std::ios::binary);
        return Data(std::istreambuf_iterator<char>(f),{});
    };
    std::ifstream f(".build/mix-rear",std::ios::binary);
    std::vector<double> wave(10240);
    f.seekg(-std::streamoff(wave.size()*8),std::ios::end);
    CHECK(f.read(reinterpret_cast<char*>(wave.data()),wave.size()*8));
    f.seekg(0);
    for (unsigned i=0;i<2;++i) {
        Music program(table("books"),table("qmf"),table("aspx"));
        std::vector<float> out;
        for (unsigned j=0;j<5;++j) {
            uint16_t n;
            CHECK(f.read(reinterpret_cast<char*>(&n),2));
            Data data(n);
            CHECK(f.read(reinterpret_cast<char*>(data.data()),n));
            out=program.decode(data);
            CHECK(out.size()==11*2048);
        }
        for (unsigned c=0;c<11;++c) {
            double scale=0,peak=0,error=0;
            CHECK(f.read(reinterpret_cast<char*>(&scale),8));
            for (unsigned k=0;k<2048;++k) {
                double expected=wave[k+8192-1313]*scale/2;
                peak=std::max(peak,std::abs(expected));
                error=std::max(error,std::abs(expected-out[k*11+c]));
            }
            CHECK(error<=.005*peak+1e-10);
        }
    }
}
TEST(program_gain_groups) {
    auto load=[](const char* path) {
        std::ifstream f(path,std::ios::binary);
        return Data(std::istreambuf_iterator<char>(f),{});
    };
    auto b=load(".build/books"),q=load(".build/qmf"),a=load(".build/aspx"),t=load(".build/metadata");
    std::ifstream f(".build/mix-drc",std::ios::binary);
    std::vector<double> wave(10240);
    CHECK(f.read(reinterpret_cast<char*>(wave.data()),81920));
    for (unsigned cfg=1;cfg<=3;++cfg) for (bool assoc:{false,true}) {
        Music m(b,q,a);
        PlaybackOptions opt;
        opt.dynamics=true;
        m.configure(t,opt);
        std::vector<float> pcm;
        for (unsigned j=0;j<5;++j) {
            uint16_t size;
            CHECK(f.read(reinterpret_cast<char*>(&size),2) && size<1000);
            Data raw(size);
            CHECK(f.read(reinterpret_cast<char*>(raw.data()),size));
            pcm=m.decode(raw);
        }
        double line[7];
        CHECK(f.read(reinterpret_cast<char*>(line),56));
        CHECK(pcm.size()==6*2048);
        for (unsigned c=0;c<6;++c) {
            double db=-6-(assoc?(c<2?9:3):0);
            double group=c<2 || c==5?.5:c==2?1:2;
            // The mono input is a centre feed before being panned right.
            double mix=(line[c]*group*std::pow(10.,db/20)+(c==1?line[6]*std::pow(10.,-.15):0))*.5;
            double peak=0,diff=0;
            for (unsigned j=0;j<2048;++j) {
                double y=wave[8192+j-1313]*mix;
                peak=std::max(peak,std::abs(y));
                diff=std::max(diff,std::abs(pcm[j*6+c]-y));
            }
            CHECK(diff<.005*peak+1e-11);
        }
    }
}
TEST(program_compression_curve) {
    auto load=[](const char* path) {
        std::ifstream f(path,std::ios::binary);
        return Data(std::istreambuf_iterator<char>(f),{});
    };
    auto b=load(".build/books"),q=load(".build/qmf"),a=load(".build/aspx"),t=load(".build/metadata");
    std::ifstream f(".build/mix-curve",std::ios::binary);
    std::vector<double> wave(10240);
    CHECK(f.read(reinterpret_cast<char*>(wave.data()),81920));
    for (bool assoc:{false,true}) {
        std::array<Data,5> packets;
        for (auto& raw:packets) {
            uint16_t size;
            CHECK(f.read(reinterpret_cast<char*>(&size),2) && size<1000);
            raw.resize(size);
            CHECK(f.read(reinterpret_cast<char*>(raw.data()),size));
        }
        double line[7];
        CHECK(f.read(reinterpret_cast<char*>(line),56));
        auto process=[&](std::optional<double> scale,bool on) {
            Music m(b,q,a);
            PlaybackOptions opt;
            opt.target=-19;
            opt.dynamics=on;
            opt.fullScale=scale;
            m.configure(t,opt);
            std::vector<float> pcm;
            for (auto& packet:packets) pcm=m.decode(packet);
            return pcm;
        };
        rejects([&]{process({},true);});
        for (double scale:{0.,1e20,1e-20}) {
            auto pcm=process(scale?std::optional(scale):std::nullopt,scale!=0);
            CHECK(pcm.size()==6*2048);
            double gain=scale?std::pow(10.,scale>1?.3:-.6):1.;
            for (unsigned c=0;c<6;++c) {
                double db=-6-(assoc?(c<2?9:3):0);
                // Program levelling by +6 dB cancels the two-stream divisor.
                double mix=line[c]*std::pow(10.,db/20)+(c==1?line[6]*std::pow(10.,-.15):0);
                double peak=0,diff=0;
                for (unsigned j=0;j<2048;++j) {
                    double y=wave[8192+j-1313]*mix*gain;
                    peak=std::max(peak,std::abs(y));
                    diff=std::max(diff,std::abs(pcm[j*6+c]-y));
                }
                CHECK(diff<.005*peak+1e-11);
            }
        }
    }
}

TEST(channel_layout_unions) {
    auto table=[](std::string name) {
        std::ifstream f(".build/"+name,std::ios::binary);
        return Data(std::istreambuf_iterator<char>(f),{});
    };
    Music seed(table("books"),table("qmf"),table("aspx"));
    std::ifstream in(".build/channel-unions",std::ios::binary);
    std::array<double,2048> basis;
    CHECK(in.read(reinterpret_cast<char*>(basis.data()),sizeof(basis)));
    unsigned rendered=0;
    for (unsigned m=0;m<16;++m) for (unsigned n=0;n<16;++n) {
        uint16_t size;
        CHECK(in.read(reinterpret_cast<char*>(&size),2));
        unsigned width=in.get();
        CHECK(width<=24);
        Data data(size);
        CHECK(in.read(reinterpret_cast<char*>(data.data()),size));
        auto header=parse(data);
        CHECK(header.groups.size()==2 && header.groups[0].audio.front().channelMode==m &&
              header.groups[1].audio.front().channelMode==n);
        Music player(seed);
        if (!width) {
            rejects([&]{player.decode(data);},Error::unsupported);
            continue;
        }
        std::array<double,24> line;
        CHECK(in.read(reinterpret_cast<char*>(line.data()),8*width));
        std::vector<float> pcm;
        try {pcm=player.decode(data);}
        catch (Error) {std::printf("Rejected modes %u, %u\n",m,n);throw;}
        CHECK(player.channelCount()==width && pcm.size()==2048*width);
        for (unsigned c=0;c<width;++c) {
            double error=0,peak=0;
            for (unsigned k=0;k<2048;++k) {
                double target=k<1313?0.:line[c]*basis[k-1313];
                error=std::max(error,std::abs(target-pcm[k*width+c]));
                peak=std::max(peak,std::abs(target));
            }
            CHECK(error<=peak*.005+1e-9);
        }
        ++rendered;
    }
    std::printf("Channel unions: %u decoded, %u without a common speaker layout\n",rendered,256-rendered);
    CHECK(rendered>230);
}
TEST(pan_into_larger_channel_layouts) {
    using detail::ChannelOrder;
    auto check=[](unsigned mode,unsigned angle,unsigned slot) {
        auto gains=ChannelOrder(mode).position(angle);
        for (unsigned c=0;c<gains.size();++c) CHECK(std::abs(gains[c]-(c==slot))<1e-12);
    };
    for (unsigned m:{7,8}) {
        check(m,200,5);
        check(m,40,6);
    }
    for (unsigned m:{9,10}) {
        check(m,20,1);
        auto rear=ChannelOrder(m).position(120);
        CHECK(std::abs(rear[3]-std::sqrt(.5))<1e-12 && rear[3]+rear[4]>1.41);
        CHECK(rear[5]==0 && rear[6]==0);
    }
    for (unsigned m:{11,12,13,14}) {
        check(m,150,7);
        check(m,90,8);
        check(m,0,2);
    }
    for (unsigned m:{13,14}) {
        check(m,210,11);
        check(m,30,12);
        check(m,200,0);
        check(m,40,1);
    }
    check(15,0,4);
    check(15,150,8);
    check(15,40,23);
}
TEST(immersive_presence_combinations) {
    auto table=[](std::string name) {
        std::ifstream f(".build/"+name,std::ios::binary);
        return Data(std::istreambuf_iterator<char>(f),{});
    };
    Music seed(table("books"),table("qmf"),table("aspx"));
    auto metadata=table("metadata");
    seed.configure(metadata,{});
    std::ifstream in(".build/channel-presence",std::ios::binary);
    std::array<double,2048> basis;
    CHECK(in.read(reinterpret_cast<char*>(basis.data()),sizeof(basis)));
    for (unsigned a=0;a<16;++a) for (unsigned b=0;b<16;++b) {
        uint16_t size;
        CHECK(in.read(reinterpret_cast<char*>(&size),2));
        unsigned width=in.get(),mask=in.get();
        CHECK(width>=11 && width<=14 && mask<=15);
        Data data(size);
        CHECK(in.read(reinterpret_cast<char*>(data.data()),size));
        auto header=parse(data);
        CHECK(header.groups.size()==2 && header.groups[0].audio.front().presence==a &&
              header.groups[1].audio.front().presence==b);
        std::array<double,14> line;
        CHECK(in.read(reinterpret_cast<char*>(line.data()),8*width));
        Music player(seed);
        auto pcm=player.decode(data);
        CHECK(player.metadata().mix.presence==mask);
        const auto layout=detail::dryOrder(header,header.presentations.front());
        const auto active=detail::activeColumns(header,header.presentations.front(),layout);
        for (unsigned c=0;c<width;++c) CHECK(bool(active&(1u<<c))==(line[c]!=0));
        CHECK(player.channelCount()==width && pcm.size()==2048*width);
        for (unsigned c=0;c<width;++c) {
            double error=0,peak=0;
            for (unsigned k=0;k<2048;++k) {
                double target=k<1313?0.:line[c]*basis[k-1313];
                error=std::max(error,std::abs(target-pcm[k*width+c]));
                peak=std::max(peak,std::abs(target));
            }
            CHECK(error<=peak*.005+1e-9);
        }
    }
}
