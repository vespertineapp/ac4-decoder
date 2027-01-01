// Measure the implemented converter through its float interface.
// Build at the repository root. No external signals or numeric data needed.
#include "resample.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace {
using Complex=std::complex<double>;
constexpr unsigned size=8192, width=256;
constexpr double tau=2*std::numbers::pi;
using Kernel=std::array<double,width>;
double db(double a) {return 20*std::log10(a);}

void fft(std::vector<Complex>& x) {
    for (unsigned i=1,j=0;i<size;++i) {
        unsigned bit=size/2;
        while (j&bit) {j^=bit;bit>>=1;}
        j|=bit;
        if (i<j) std::swap(x[i],x[j]);
    }
    for (unsigned half=1;half<size;half*=2) {
        for (unsigned j=0;j<half;++j) {
            const auto w=std::polar(1.,-std::numbers::pi*j/half);
            for (unsigned i=j;i<size;i+=half*2) {
                auto a=x[i],b=x[i+half]*w;
                x[i]=a+b;
                x[i+half]=a-b;
            }
        }
    }
}

std::vector<Kernel> impulses(unsigned index,unsigned p,unsigned q) {
    // Each lane marks one input residue modulo 256. After startup exactly
    // one impulse in that lane falls in each 256-sample support interval.
    std::vector<Kernel> phases(p);
    constexpr unsigned lanes=128,n=2048;
    for (unsigned base:{0u,lanes}) {
        ac4::RateConverter converter(index,lanes);
        std::vector<float> in(n*lanes),out(2*n*lanes);
        for (unsigned i=0;i<n;++i)
            if ((i%width)/lanes==base/lanes) in[i*lanes+i%lanes]=1;
        if (converter.process(in,0,out)!=n*p/q) throw std::runtime_error("clock");
        for (unsigned j=300;j<300+p;++j) {
            const auto last=j*q/p,r=j*q%p;
            for (unsigned c=0;c<lanes;++c)
                phases[r][(last-base-c)%width]=out[j*lanes+c];
        }
    }
    return phases;
}

struct Bin {
    Complex mean{};
    double variation{};
    void add(Complex z,unsigned count) {
        auto delta=z-mean;
        mean+=delta/double(count);
        variation+=(delta*std::conj(z-mean)).real();
    }
};

void measure(unsigned index,unsigned p,unsigned q) {
    auto phases=impulses(index,p,q);
    const double inputHz=48000.*q/p;
    const double edge=.92*std::min(inputHz,48000.)/2;
    std::vector<Bin> bins(size/2+1);
    double low=1,high=1,angle=0,delay=0,alias=0,images=0;
    Complex probe{};
    for (unsigned r=0;r<p;++r) {
        const double fraction=double(r)/p;
        std::vector<Complex> h(size),moment(size);
        for (unsigned k=0;k<width;++k) {
            h[k]=phases[r][k];
            moment[k]=double(k)*h[k];
            probe+=h[k]*std::polar(1.,tau*22125/inputHz*(128-fraction-k))/double(p);
        }
        fft(h);
        fft(moment);
        for (unsigned k=0;k<=size/2;++k) {
            const double hz=inputHz*k/size,gain=std::abs(h[k]);
            if (p<q && hz>=24000) alias=std::max(alias,gain);
            if (hz>edge) continue;
            const auto z=h[k]*std::polar(1.,tau*k/size*(128-fraction));
            bins[k].add(z,r+1);
            low=std::min(low,gain);
            high=std::max(high,gain);
            angle=std::max(angle,std::abs(std::arg(z)));
            const double lag=fraction+(moment[k]/h[k]).real();
            delay=std::max(delay,std::abs(lag-128));
        }
    }
    // Parseval on one period of the phase sequence. All noncarrier
    // components combined, referred to the coherent tone.
    for (const auto& bin:bins)
        if (std::abs(bin.mean)>0)
            images=std::max(images,std::sqrt(bin.variation/p)/std::abs(bin.mean));
    std::printf("%u/%u input %.6f Hz, pass through %.4f Hz, %.4f Hz grid\n"
                "  gain [%+.9f, %+.9f] dB, ripple %.9f dB, 22125 Hz %+.9f dB\n"
                "  phase error %.9g rad, delay 128 +/- %.9g input, nominal %.9f output\n"
                "  noncarrier %.3f dBc\n",p,q,inputHz,edge,inputHz/size,
                db(low),db(high),db(high/low),db(std::abs(probe)),angle,delay,128.*p/q,db(images));
    if (p<q) std::printf("  alias band 24000..%.1f Hz, maximum %.3f dB\n",inputHz/2,db(alias));
    if (!(db(high/low)<.001 && angle<1e-5 && delay<.001 && images<1e-5 && alias<1e-5))
        throw std::runtime_error("response out of range");
}
}

int main() {
    measure(2,15,16);
    measure(4,25,24);
    measure(3,1001,960);
}
