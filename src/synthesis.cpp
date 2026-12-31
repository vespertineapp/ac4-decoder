#include "synthesis.hpp"
#include "bits.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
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

// Unnormalized positive-exponent DFT. The validated lengths have no prime
// factors other than 2, 3 and 5. Merge in place after the strided subtransforms.
void inverse(const Complex* source, Complex* dest, unsigned n, unsigned stride,
             const std::vector<Complex>& root) noexcept {
    if (n==1) { *dest=*source; return; }
    const unsigned radix=n%2==0 ? 2 : n%3==0 ? 3 : 5;
    const unsigned size=n/radix;
    for (unsigned r=0; r<radix; ++r)
        inverse(source+r*stride,dest+r*size,size,stride*radix,root);
    for (unsigned j=0; j<size; ++j) {
        if (radix==2) {
            const Complex even=dest[j], odd=dest[j+size]*root[j*stride];
            dest[j]=even+odd;
            dest[j+size]=even-odd;
        } else {
            std::array<Complex,5> values;
            for (unsigned k=0; k<radix; ++k) {
                Complex v=dest[j];
                for (unsigned r=1; r<radix; ++r)
                    v+=dest[j+r*size]*root[((j+k*size)*r%n)*stride];
                values[k]=v;
            }
            for (unsigned k=0; k<radix; ++k) dest[j+k*size]=values[k];
        }
    }
}

double rising(const std::vector<double>& half, unsigned n, unsigned i) noexcept {
    const unsigned start=(n-unsigned(half.size()))/2;
    if (i<start) return 0;
    return i-start<half.size() ? half[i-start] : 1;
}
}

Synthesis::Synthesis(unsigned frameLength, unsigned hz) : full(frameLength),previous(frameLength) {
    detail::require(hz==44100 || hz==48000 || hz==96000 || hz==192000);
    const unsigned scale=hz==44100 ? 1 : hz/48000;
    constexpr std::array<double,5> alpha{3,4,4.5,5,6};
    for (unsigned base : {2048,1920,1536}) {
        if (hz==44100 && base!=2048) continue;
        for (unsigned i=0; i<alpha.size(); ++i) {
            const unsigned n=(base>>i)*scale;
            if (full!=n && plans.empty()) continue;
            auto& plan=plans.emplace_back();
            plan.n=n;
            plan.left=window(n,alpha[i]);
            for (unsigned j=0; j<n/2; ++j) {
                plan.shift.push_back(std::polar(1.0,pi*(j+0.125)/n));
                plan.root.push_back(std::polar(1.0,4*pi*j/n));
            }
        }
        if (!plans.empty()) break;
    }
    detail::require(!plans.empty());
    history.resize(full);
    time.resize(2*full);
    input.resize(full/2);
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
        input[j]=Complex(lines[n-1-2*j],lines[2*j])*plan->shift[j];
    inverse(input.data(),output.data(),n/2,1,plan->root);
    for (unsigned j=0; j<n/2; ++j) output[j]*=plan->shift[j]/double(n);

    // Unfold the independent quarter blocks and their reflected partners.
    const unsigned q=n/4;
    for (unsigned j=0; j<q; ++j) {
        const auto low=output[j], high=output[q+j];
        time[2*j]=high.imag();
        time[n-1-2*j]=-high.imag();
        time[n/2-1-2*j]=-low.real();
        time[n/2+2*j]=low.real();
        time[n+2*j]=high.real();
        time[2*n-1-2*j]=high.real();
        time[3*n/2-1-2*j]=-low.imag();
        time[3*n/2+2*j]=-low.imag();
    }

    const auto& half=shorter->left;
    const unsigned old=(full-previous)/2, start=(full-n)/2;
    for (unsigned i=0; i<previous; ++i)
        history[old+i]*=rising(half,previous,previous-1-i);
    for (unsigned i=0; i<n; ++i) history[start+i]+=time[i]*rising(half,n,i);
    std::copy_n(history.begin(),n,pcm.begin());
    for (unsigned i=0; i<start; ++i) history[i]=history[n+i];
    std::copy_n(time.begin()+n,n,history.begin()+start);
    std::fill(history.begin()+start+n,history.end(),0);
    previous=n;
    return true;
}
}
