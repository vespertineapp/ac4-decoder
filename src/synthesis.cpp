#include "synthesis.hpp"
#include "bits.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <mutex>
#include <numbers>

namespace ac4 {
namespace {
using Complex = std::complex<double>;
constexpr double pi=std::numbers::pi;

// I0(z) evaluated as a series in z^2/4. Here |z| never exceeds 6*pi.
double kernel(double quarterSquare) {
    double sum=1, term=1;
    for (unsigned k=1; k<=64; ++k) {
        term*=quarterSquare/(k*k);
        sum+=term;
        if (term<sum*std::numeric_limits<double>::epsilon()) break;
    }
    return sum;
}

std::vector<double> window(unsigned n, double alpha) {
    std::vector<double> left(n);
    // The common denominator I0(pi*alpha) cancels in the KBD ratio.
    double cumulative=0;
    for (unsigned i=0; i<n; ++i) {
        const double t=double(i)/n;
        cumulative+=kernel((pi*alpha)*(pi*alpha)*t*(1-t));
        left[i]=cumulative;
    }
    const double denominator=cumulative+1; // symmetric endpoint i=n
    for (auto& v : left) v=std::sqrt(v/denominator);
    return left;
}

// Validated FFT lengths are powers of two times 1, 3 or 15. Handle the
// small odd part first, preserving the original order of the summation.
template<unsigned radix,unsigned size>
void oddStage(Complex* x,const Complex* roots,unsigned stride) noexcept {
    for (unsigned j=0;j<size;++j) {
        std::array<Complex,radix> values;
        for (unsigned k=0;k<radix;++k) {
            Complex v=x[j];
            for (unsigned r=1;r<radix;++r)
                v+=x[j+r*size]*roots[((j+k*size)*r%(size*radix))*stride];
            values[k]=v;
        }
        for (unsigned k=0;k<radix;++k) x[j+k*size]=values[k];
    }
}

double rising(const std::vector<double>& half, unsigned n, unsigned i) noexcept {
    const unsigned start=(n-unsigned(half.size()))/2;
    if (i<start) return 0;
    return i-start<half.size() ? half[i-start] : 1;
}
}

void Synthesis::Plan::build(unsigned length,double alpha) {
    n=length;
    const unsigned count=n/2;
    left=window(n,alpha);
    shift.resize(count);
    root.resize(count);
    order.resize(count);
    odd=count;
    while (!(odd%2)) odd/=2;
    for (unsigned j=0;j<count;++j) {
        shift[j]=std::polar(1.0,pi*(j+0.125)/n);
        // Reverse mixed-radix digits during the pre-rotation. The
        // in-place FFT then walks contiguous groups at every stage.
        unsigned pos=0,value=j;
        for (unsigned m=count;m>1;) {
            const unsigned radix=m%2==0?2:m%3==0?3:5;
            pos=pos*radix+value%radix;
            value/=radix;
            m/=radix;
        }
        order[j]=uint16_t(pos);
    }
    // [0,odd) contains the odd DFT, [step,2*step) each binary stage.
    for (unsigned j=0;j<odd;++j)
        root[j]=std::polar(1.0,4*pi*(j*(count/odd))/n);
    for (unsigned step=odd;step<count;step*=2) {
        const auto stride=count/(step*2);
        for (unsigned j=0;j<step;++j)
            root[step+j]=std::polar(1.0,4*pi*(j*stride)/n);
    }
}

void Synthesis::Plan::inverse(Complex* x) const noexcept {
    const auto count=n/2;
    if (odd==3) {
        for (unsigned i=0;i<count;i+=3) oddStage<3,1>(x+i,root.data(),1);
    } else if (odd==15) {
        for (unsigned i=0;i<count;i+=5) oddStage<5,1>(x+i,root.data(),3);
        for (unsigned i=0;i<count;i+=15) oddStage<3,5>(x+i,root.data(),1);
    }
    for (unsigned step=odd;step<count;step*=2) {
        for (unsigned i=0;i<count;i+=2*step) {
            for (unsigned j=0;j<step;++j) {
                const Complex even=x[i+j],oddPart=x[i+j+step]*root[step+j];
                x[i+j]=even+oddPart;
                x[i+j+step]=even-oddPart;
            }
        }
    }
}

Synthesis::Synthesis(unsigned frameLength, unsigned hz) : full(frameLength),previous(frameLength) {
    detail::require(hz==44100 || hz==48000 || hz==96000 || hz==192000);
    const unsigned scale=hz==44100 ? 1 : hz/48000;
    constexpr std::array<double,5> alpha{3,4,4.5,5,6};
    constexpr std::array<unsigned,3> bases{2048,1920,1536};

    // At most three multipliers, three bases and five window lengths.
    // Publish immutable plans once on the worker. Channels and seek
    // snapshots retain only a view. No cache access during process().
    constexpr auto capacity=3*bases.size()*alpha.size();
    static std::array<Plan,capacity> bank;
    static std::array<std::once_flag,capacity> initialized;
    for (unsigned family=0;family<bases.size();++family) {
        if (hz==44100 && family) break;
        const auto base=bases[family]*scale;
        const auto begin=((scale/2)*bases.size()+family)*alpha.size();
        for (unsigned i=0;i<alpha.size();++i) {
            if (full!=(base>>i)) continue;
            for (unsigned j=i;j<alpha.size();++j)
                std::call_once(initialized[begin+j],[&] {bank[begin+j].build(base>>j,alpha[j]);});
            plans=std::span(bank).subspan(begin+i,alpha.size()-i);
            break;
        }
        if (!plans.empty()) break;
    }
    detail::require(!plans.empty());
    history.resize(full);
    output.resize(full/2);
}

void Synthesis::reset() noexcept {
    std::fill(history.begin(),history.end(),0);
    previous=full;
}

bool Synthesis::process(std::span<const double> lines, std::span<double> pcm) noexcept {
    if (lines.size()!=pcm.size() || lines.size()>full) return false;
    const unsigned n=unsigned(lines.size());
    const Plan *plan=nullptr, *shorter=nullptr;
    for (const auto& p : plans) {
        if (p.n==n) plan=&p;
        if (p.n==std::min(previous,n)) shorter=&p;
    }
    if (!plan || !shorter) return false;
    for (double x : lines)
        if (!(std::abs(x)<=std::numeric_limits<float>::max())) return false;

    // The two minus signs from the standard's pre/post rotations cancel.
    for (unsigned j=0; j<n/2; ++j)
        output[plan->order[j]]=Complex(lines[n-1-2*j],lines[2*j])*plan->shift[j];
    plan->inverse(output.data());
    for (unsigned j=0; j<n/2; ++j) output[j]*=plan->shift[j]/double(n);

    // Unfold directly into the overlap, keeping the new right half in
    // the transformed domain until all samples using the old half are read.
    const unsigned q=n/4;
    const auto& half=shorter->left;
    const unsigned old=(full-previous)/2, start=(full-n)/2;
    for (unsigned i=0;i<previous;++i)
        history[old+i]*=rising(half,previous,previous-1-i);
    auto add=[&](unsigned i,double sample) {
        history[start+i]+=sample*rising(half,n,i);
    };
    for (unsigned j=0;j<q;++j) {
        const auto low=output[j], high=output[q+j];
        add(2*j,high.imag());
        add(n-1-2*j,-high.imag());
        add(n/2-1-2*j,-low.real());
        add(n/2+2*j,low.real());
    }
    std::copy_n(history.begin(),n,pcm.begin());
    for (unsigned i=0;i<start;++i) history[i]=history[n+i];
    for (unsigned j=0;j<q;++j) {
        const auto low=output[j], high=output[q+j];
        history[start+2*j]=history[start+n-1-2*j]=high.real();
        history[start+n/2-1-2*j]=history[start+n/2+2*j]=-low.imag();
    }
    std::fill(history.begin()+start+n,history.end(),0);
    previous=n;
    return true;
}
}
