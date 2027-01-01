#include "check.hpp"
#include "qmf.hpp"
#include "synthesis.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <future>
#include <limits>
#include <numbers>

using namespace test;
namespace {
using Signal=std::vector<double>;
// Distinct, exactly representable coefficients, including both signs.
// Exercise the full ten-slot filter without the external table pack.
double tap(unsigned i) {
    return i<640?(int(i)-320)/512.:0.;
}
QmfPlan syntheticFilter() {
    Data w;
    for (unsigned i=0;i<640;++i) {
        const auto bits=std::bit_cast<uint64_t>(tap(i));
        for (unsigned j=8;j;--j) w.push_back(uint8_t(bits>>(8*(j-1))));
    }
    return QmfPlan(w);
}
}

TEST(qmf_all_impulse_phases_and_history_wraps) {
    const auto plan=syntheticFilter();
    QmfBank bank;
    constexpr auto unit=std::numbers::pi/64;
    double peak=0;
    // The 13-slot spacing walks all ten head positions. Change the
    // input phase and synthesis bin on each impulse.
    for (unsigned p=0;p<64;++p) {
        for (unsigned age=0;age<13;++age) {
            std::array<double,64> x{};
            if (!age) x[p]=1;
            QmfSlot analysis;
            bank.analyze(plan,x,analysis);
            const auto pos=age*64+63-p;
            for (unsigned k=0;k<64;++k) {
                const double angle=unit*(k+.5)*(pos%128-.5);
                const auto expected=tap(pos)*std::polar(1.,angle);
                const auto error=std::abs(analysis[k]-expected);
                CHECK(error<1e-12);
                peak=std::max(peak,error);
            }
            QmfSlot input{};
            if (!age) input[p]={.5,-.25};
            bank.synthesize(plan,input,x);
            for (unsigned j=0;j<64;++j) {
                const double angle=unit*(p+.5)*(j+64*(age%2)-127.5);
                const auto expected=tap(age*64+j)*(.5*std::cos(angle)+.25*std::sin(angle))/64;
                const auto error=std::abs(x[j]-expected);
                CHECK(error<1e-13);
                peak=std::max(peak,error);
            }
        }
    }
    std::printf("QMF synthetic impulse peak absolute error %.12g\n",peak);
}

TEST(qmf_dry_in_place_equals_split_at_every_length) {
    const auto plan=syntheticFilter();
    for (unsigned n:{384,512,768,960,1024,1536,1920,2048}) {
        AlignedQmf dry(n),split(n);
        Signal input(n),output(n);
        QmfFrame frame;
        auto slots=std::span(frame).first(n/64);
        for (unsigned t=0;t<15;++t) {
            if (t==7) {
                dry.reset();
                split.reset();
                input.back()=std::numeric_limits<double>::quiet_NaN();
                CHECK(!dry.process(plan,input,input));
                CHECK(!split.analysis(plan,input,slots));
            }
            for (unsigned i=0;i<n;++i) input[i]=std::sin((n*t+i)*.0421);
            CHECK(split.analysis(plan,input,slots));
            CHECK(split.synthesis(plan,slots,output));
            CHECK(dry.process(plan,input,input));
            CHECK(output==input);
        }
    }
}

TEST(imdct_parallel_channels_and_checkpoints) {
    // Different multipliers may use the same FFT size with different
    // Kaiser windows. Open multiple banks concurrently, then fork each
    // with non-zero history as a seek checkpoint would.
    auto run=[] {
        Signal result;
        for (unsigned hz:{48000,96000,192000}) {
            for (unsigned n:{1536,1920,2048}) {
                Synthesis s(n,hz),control(n,hz);
                Signal x(n),y(n),expected(n);
                x[17]=double(n);
                CHECK(s.process(x,y));
                result.insert(result.end(),y.begin(),y.end());
                CHECK(control.process(x,expected));
                CHECK(control.process(x,expected));
                auto copy=s;
                Signal shortBlock(n/4);
                CHECK(s.process(shortBlock,shortBlock));
                s.reset();
                CHECK(copy.process(x,x));
                CHECK(x==expected);
                result.insert(result.end(),x.begin(),x.end());
            }
        }
        return result;
    };
    auto a=std::async(std::launch::async,run);
    auto b=std::async(std::launch::async,run);
    const auto reference=run();
    CHECK(a.get()==reference);
    CHECK(b.get()==reference);
    CHECK(reference[128]!=reference[128+2*(1536+1920+2048)]);
}
