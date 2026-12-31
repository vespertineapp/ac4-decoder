#include "check.hpp"
#include "synthesis.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

using namespace test;
namespace {
using Signal = std::vector<double>;
constexpr auto pi = std::numbers::pi;
// Independent quadrature for I0, using the integral over the unit circle.
Signal halfWindow(unsigned n, unsigned scale=1) {
    const auto base = n/scale;
    const double alpha = base>=1536 ? 3 : base>=768 ? 4 : base>=384 ? 4.5 : base>=192 ? 5 : 6;
    Signal cumulative;
    double sum=0;
    for (unsigned j=0;j<=n;++j) {
        const double x=2.0*j/n-1.0;
        const double z=pi*alpha*std::sqrt(1-x*x);
        for (unsigned i=0;i<48;++i) sum+=std::exp(z*std::cos((i+0.5)*pi/48));
        if (j<n) cumulative.push_back(sum);
    }
    for (auto& w : cumulative) w=std::sqrt(w/sum);
    return cumulative;
}
double basis(unsigned n, unsigned t, unsigned k) {
    return std::cos(pi/n*(t+0.5+n/2)*(k+0.5));
}
double error=0;
void compare(double actual, double wanted, double tolerance) {
    const auto diff=std::abs(actual-wanted);
    error=std::max(error,diff);
    CHECK(diff<tolerance);
}
// Direct analysis against an externally specified time signal. Offset zero
// of the signal corresponds to the first output sample of the first block.
Signal analyze(const Signal& signal, unsigned pos, unsigned n, unsigned before, unsigned after) {
    auto left=halfWindow(std::min(before,n)), right=halfWindow(std::min(after,n));
    Signal window(2*n,1.0), lines(n);
    const auto lead=(n-left.size())/2, tail=(n-right.size())/2;
    std::fill_n(window.begin(),lead,0);
    std::fill_n(window.rbegin(),tail,0);
    std::copy(left.begin(),left.end(),window.begin()+lead);
    std::copy(right.begin(),right.end(),window.rbegin()+tail);
    for (unsigned j=0;j<2*n;++j) {
        const double sample=2*window[j]*signal.at(pos+j);
        if (sample!=0) for (unsigned k=0;k<n;++k) lines[k]+=sample*basis(n,j,k);
    }
    return lines;
}
void roundTrip(unsigned full, std::vector<unsigned> blocks, bool impulse) {
    Synthesis bank(full,48000);
    unsigned total=0;
    for (unsigned n : blocks) total+=n;
    Signal source(total+full);
    if (impulse) {
        for (auto t : {full+1,full+full/2-1,full*2-1,full*2+1}) source.at(t)=0.75;
    } else {
        for (unsigned t=full;t<total;++t)
            source[t]=0.21*std::sin(2*pi*t*437/48000)+0.4*std::cos(2*pi*t*9511/48000);
    }
    unsigned start=0;
    for (size_t i=0;i<blocks.size();++i) {
        unsigned n=blocks[i];
        auto x=analyze(source,start+(full-n)/2,n,i?blocks[i-1]:full,
                       i+1<blocks.size()?blocks[i+1]:full);
        Signal out(n);
        CHECK(bank.process(x,out));
        for (unsigned j=0;j<n;++j) compare(out[j],source[start+j],1e-10);
        start+=n;
    }
}
}
TEST(imdct_basis_and_windows) {
    error=0;
    for (unsigned hz : {44100,48000,96000,192000}) {
        unsigned scale=hz==44100?1:hz/48000;
        for (unsigned base : {1536,1920,2048}) {
            if (hz==44100 && base!=2048) continue;
            for (unsigned n=base*scale;n>=base*scale/16;n/=2) {
                Synthesis bank(n,hz);
                Signal x(n), out(n);
                const auto window=halfWindow(n,scale);
                x[0]=0.25*n; x[n/2]=-0.5*n; x[n-1]=0.125*n;
                for (unsigned pass=0;pass<2;++pass) {
                    CHECK(bank.process(x,out));
                    for (unsigned t=0;t<n;++t) {
                        const auto j=t+pass*n;
                        double expected=0.25*basis(n,j,0)-0.5*basis(n,j,n/2)+0.125*basis(n,j,n-1);
                        compare(out[t],expected*window[pass?n-1-t:t],3e-11);
                    }
                    std::fill(x.begin(),x.end(),0);
                }
            }
        }
    }
    std::printf("basis and windows max absolute error %.12g\n",error);
}
TEST(switched_impulses) {
    error=0;
    roundTrip(1920,{1920,480,480,960,1920,1920},true);
    roundTrip(2048,{2048,1024,128,128,128,128,128,128,128,128,2048,2048},true);
    std::printf("switched impulses max absolute error %.12g\n",error);
}
TEST(switched_tones) {
    error=0;
    roundTrip(1536,{1536,384,384,768,96,96,96,96,96,96,96,96,768,1536},false);
    std::printf("switched tones max absolute error %.12g\n",error);
}
TEST(invalid_transform_and_reset) {
    rejects([]{Synthesis s(8193,192000);},Error::malformed);
    rejects([]{Synthesis s(1920,44100);},Error::malformed);
    rejects([]{Synthesis s(2048,32000);},Error::malformed);
    Synthesis s(2048,48000);
    Signal out(2048,42), x(2048);
    CHECK(!s.process(Signal(1920),out));
    CHECK(!s.process(Signal(127),std::span(out).first(127)));
    CHECK(!s.process(x,std::span(out).first(256)));
    x[18]=std::numeric_limits<double>::infinity();
    CHECK(!s.process(x,out));
    x[18]=std::numeric_limits<double>::quiet_NaN();
    CHECK(!s.process(x,out));
    CHECK(out==Signal(2048,42));
    x[18]=100;
    CHECK(s.process(x,out));
    s.reset();
    CHECK(s.process(Signal(2048),out));
    CHECK(out==Signal(2048));
}
