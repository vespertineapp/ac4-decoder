#include "check.hpp"
#include "metadata.hpp"
#include <random>
#include <cmath>
using namespace test;
// Keep the by-value MixInfo in its own frame. With Clang ASan at -O1 the
// exception path can leave its argument space on the stack until the loop exits.
[[gnu::noinline]] static Metadata parseMatrix(Bytes bytes,unsigned mode,unsigned presence) {
    return presentationMetadata(bytes,mode,{},1,presence);
}
TEST(custom_matrix) {
    std::mt19937 rng(127);
    for (unsigned mode=11;mode<=14;++mode) for (unsigned p=0;p<16;++p) {
        const unsigned tops=p&3;
        const bool back=p&8,screen=mode>12,low=!(mode&1);
        for (unsigned target=0;target<5;++target) {
            Writer w;
            w.put(16,0);
            bool enabled=tops && (!screen || back) && (back || target<2);
            if (tops && (!screen || back)) w.put(1,enabled);
            if (enabled) {
                w.put(2,0);
                w.put(back?3:1,target);
                if (screen) {w.put(1,1);w.put(3,2);}
                if (!target || target==3) {
                    w.put(1,1); w.put(3,4);
                    if (tops==3) {w.put(target?2:1,0);w.put(3,0);}
                }
                if (tops==3 && (target==1 || target==4)) w.put(3,4);
                if (target<3 && back) w.put(3,0);
            }
            w.put(8,0);
            auto m=parseMatrix(w.data,mode,p);
            CHECK(m.end==w.count);
            unsigned n=11+2*screen+low;
            std::vector<float> input(n);
            for (unsigned i=0;i<n;++i) input[i]=float(i+1);
            auto out=customMix(input,mode,m.mix,ChannelTarget(target));
            CHECK(out.size()==5+2*target+low-(target>=3?4:0));
            if (low) CHECK(out.back()==input.back());
            if (enabled) {
                double l=screen?13:1;
                if (target==0 || target==3) l+=(tops==2?10:8)*.5;
                CHECK(std::abs(out[0]-l)<1e-6);
                CHECK(out[2]==(p&4?3:0));
                if (target==0) CHECK(out[3]==4+back*6+(tops==3?10:0));
                if (target==1) CHECK(out[5]==(tops==3?9:tops==2?10:8));
                if (target==3 && tops==3) CHECK(out[5]==16);
            }
            for (size_t i=0;i<w.data.size();++i) rejects([&]{parseMatrix(Bytes(w.data).first(i),mode,p);});
            for (unsigned j=0;j<64;++j) {
                auto d=w.data;
                if (j<w.count) d[j/8]^=128>>(j%8);
                else for (auto& v:d) v=uint8_t(rng());
                try {customMix(input,mode,parseMatrix(d,mode,p).mix,ChannelTarget(target));} catch(Error) {}
            }
        }
    }
}
TEST(custom_default_and_height_reuse) {
    Writer w;
    w.put(16,0);w.put(1,1);w.put(2,0);w.put(3,1);w.put(3,6);w.put(3,7);w.put(8,0);
    auto m=presentationMetadata(w.data,12);
    std::vector<float> x(12,1.f);
    for (unsigned i=0;i<9;++i) {
        auto out=customMix(x,12,m.mix,ChannelTarget(i));
        unsigned mains=5+2*(i/3);
        CHECK(out.size()==mains+2*(i%3)+1 && out.back()==1.f);
        if (i%3==1) CHECK(std::abs(out[mains]-(i<6?.5:std::sqrt(2.)))<1e-6);
        if (i==1) CHECK(!out[3]);
        if (i==5) CHECK(out==x);
    }
    rejects([&]{customMix(x,12,m.mix,ChannelTarget(9));});
}
