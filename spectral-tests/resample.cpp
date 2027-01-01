#include "check.hpp"
#include "resample.hpp"
#include <algorithm>
#include <fstream>
#include "qmf.hpp"
#include <numbers>
#include <cmath>
#include <cstring>
#include <limits>
using namespace test;

TEST(convert_clock) {
    std::ifstream file(".build/qmf",std::ios::binary);
    Data table(std::istreambuf_iterator<char>(file),{});
    QmfPlan plan(table);
    double worst=0,alias=0;
    for (unsigned index=0;index<=13;++index) {
        const bool down=index==2 || index==7 || index==10;
        const bool fractional=index==0 || index==3 || index==5 || index==8 || index==11;
        const unsigned fps=index<2?24:index==2?25:index<5?30:index<7?48:index==7?50:index<10?60:index==10?100:120;
        const unsigned n=index==13?2048:(down?51200:46080)/fps;
        const double ratio=(index==13 ? 1. : (fractional?48048.:48000.)/fps/n);
        RateConverter converter(index,2);
        CHECK(converter.delay()==(index==13?0:128));
        std::vector<float> in(n*2),out(4096*2);
        CHECK(!converter.process(in,5,out));
        CHECK(!converter.process(in,0,std::span(out).first(4)));
        for (unsigned f=0;f<10;++f) {
            for (unsigned i=0;i<n;++i) {
                in[2*i]=float(std::sin(.57*std::numbers::pi*(i+n*f)));
                in[2*i+1]=down?float(std::cos(.981*std::numbers::pi*(i+n*f))):1.f;
            }
            auto count=converter.process(in,f%5,out);
            unsigned start=unsigned(std::floor(n*f*ratio+1e-7));
            CHECK(count==unsigned(std::floor(n*(f+1)*ratio+1e-7))-start);
            if (!f) continue;
            for (unsigned i=0;i<count;++i) {
                const double t=(start+i)/ratio-converter.delay();
                worst=std::max(worst,std::abs(out[2*i]-std::sin(.57*std::numbers::pi*t)));
                if (down) alias=std::max(alias,std::abs(double(out[2*i+1])));
                else CHECK(out[2*i+1]==1.f);
            }
        }
        RateConverter total(index,1);
        AlignedQmf bank(n);
        std::vector<double> frame(n);
        frame[0]=1;
        std::vector<float> signal;
        for (unsigned f=0;f<8;++f) {
            CHECK(bank.process(plan,frame,frame));
            std::copy(frame.begin(),frame.end(),in.begin());
            auto size=total.process(std::span(in).first(n),f%5,out);
            CHECK(size);
            signal.insert(signal.end(),out.begin(),out.begin()+size);
            std::fill(frame.begin(),frame.end(),0);
        }
        auto peak=std::max_element(signal.begin(),signal.end())-signal.begin();
        CHECK(peak==std::lround((bank.signalDelay()+961+total.delay())*ratio));
        std::printf("index %u post-IMDCT through external clock, impulse peak %td\n",index,peak);
        RateConverter impulse(index,1);
        std::fill(in.begin(),in.end(),0);
        in[0]=1;
        unsigned count=impulse.process(std::span(in).first(n),0,out);
        CHECK(std::max_element(out.begin(),out.begin()+count)-out.begin()==std::lround(impulse.delay()*ratio));
    }
    std::printf("14 clocks, passband peak error %.9g, stopband peak %.9g\n",worst,alias);
    CHECK(worst<2e-6 && alias<2e-6);
    rejects([]{RateConverter bad(14,1);});
    rejects([]{RateConverter bad(0,129);});
}

TEST(dense_object_clock) {
    for (unsigned n:{25,64,128}) {
        RateConverter clock(2,n);
        std::vector<float> source(2048*n),dest(1920*n);
        for (unsigned i=0;i<source.size();++i) source[i]=1+i%n;
        for (unsigned k=0;k<2;++k) CHECK(clock.process(source,k,dest)==1920);
        for (unsigned i=0;i<dest.size();++i) CHECK(dest[i]==1+i%n);
    }
}

TEST(convert_frame_pairs) {
    // At 25 and 30000/1001 frames/s, moving a seam to the middle
    // of a longer call must preserve the complete sample sequence.
    for (unsigned rate:{2,3}) {
        const unsigned n=rate==2?2048:1536;
        RateConverter single(rate,1),paired(rate,1);
        std::vector<float> input(2*n),a(4096),b(4096);
        for (unsigned i=0;i<10;++i) {
            const unsigned phase=(2*i+1)%5;
            for (unsigned j=0;j<input.size();++j)
                input[j]=float(std::sin((j+2*i*n)*.374)+(j==n-1?1.:0.));
            auto left=single.process(std::span(input).first(n),phase,a);
            CHECK(left>0 && left<=2048);
            auto right=single.process(std::span(input).last(n),(phase+1)%5,std::span(a).subspan(left));
            CHECK(right>0);
            // The phase of a two-frame call must satisfy 2p = phase (mod 5).
            auto joined=paired.process(input,3*phase%5,b);
            CHECK(joined==left+right);
            CHECK(std::equal(a.begin(),a.begin()+joined,b.begin()));
        }
    }
}

TEST(discarded_conversion_keeps_exact_history) {
    for (unsigned rate:{2,3,4}) {
        const unsigned n=rate==2?2048:1536;
        RateConverter continuous(rate,2),replay(rate,2);
        std::vector<float> in(2*n),a(4096),b(4096);
        for (unsigned k=0;k<15;++k) {
            for (unsigned j=0;j<in.size();++j)
                in[j]=float(std::cos(.321*(k*in.size()+j)));
            const bool discard=k%3!=2;
            auto count=continuous.process(in,k%5,a);
            CHECK(count && count==replay.process(in,k%5,b,discard));
            if (!discard) CHECK(!std::memcmp(a.data(),b.data(),2*count*sizeof(float)));
        }
        in[1]=std::numeric_limits<float>::infinity();
        CHECK(!replay.process(in,0,b,true));
    }
}

TEST(composition_midpoint_on_the_output_clock) {
    // Part I 6.2.18 places the timestamp midway through the composition
    // buffer. Use the printed alignment rows, independent of AlignedQmf.
    std::ifstream file(".build/qmf",std::ios::binary);
    Data table(std::istreambuf_iterator<char>(file),{});
    QmfPlan plan(table);
    struct Clock {unsigned n,lag,p,q;};
    constexpr Clock clocks[]={
        {1920,288,1001,960},{1920,288,25,24},{2048,352,15,16},
        {1536,96,1001,960},{1536,96,25,24},{960,960,1001,960},
        {960,960,25,24},{1024,1056,15,16},{768,672,1001,960},
        {768,672,25,24},{512,1312,15,16},{384,864,1001,960},
        {384,864,25,24},{2048,352,1,1}
    };
    for (unsigned rate=0;rate<14;++rate) {
        const auto [n,lag,p,q]=clocks[rate];
        for (unsigned start=0;start<5;++start) {
            AlignedQmf bank(n);
            RateConverter converter(rate,1);
            std::vector<double> samples(n);
            samples[n/2]=1;
            std::vector<float> input(n),block(2*n),output;
            for (unsigned j=0;j<8;++j) {
                CHECK(bank.process(plan,samples,samples));
                std::copy(samples.begin(),samples.end(),input.begin());
                auto m=converter.process(input,(start+j)%5,block);
                CHECK(m==(start+j+1)*n*p/q-(start+j)*n*p/q);
                output.insert(output.end(),block.begin(),block.begin()+m);
                std::fill(samples.begin(),samples.end(),0);
            }
            const auto peak=std::max_element(output.begin(),output.end())-output.begin();
            const auto center=n/2+lag+6*64+577+(rate==13?0:128);
            const double predicted=double(center*p+start*n*p%q)/q;
            CHECK(std::abs(peak-predicted)<=.5);
            if (!start) std::printf("rate %u midpoint %.6f output samples, peak %td\n",rate,predicted,peak);
        }
    }
}
