#include "resample.hpp"
#include "bits.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <limits>
namespace ac4 {
RateConverter::RateConverter(unsigned index,unsigned count):channels(count) {
    detail::require(index<=13 && count && count<=128);
    if (index==13) return;
    if (index==2 || index==7 || index==10) {p=15;q=16;}
    else if (index==0 || index==3 || index==5 || index==8 || index==11) {p=1001;q=960;}
    else {p=25;q=24;}
    history.resize(width*count);
    // At most three immutable banks per process, independent of the channel
    // count. A new traversal still owns a fresh, zeroed input history.
    auto build=[](unsigned p,unsigned q) {
        auto coefficients=std::make_shared<std::vector<double>>(width*p);
        const double cutoff=.96*std::min(1.,double(p)/q);
        for (unsigned r=0;r<p;++r) {
            double total=0;
            for (unsigned k=0;k<width;++k) {
                const double x=k-127.-double(r)/p;
                const double a=std::numbers::pi*x;
                const double u=a/(width/2);
                const double w=.35875+.48829*std::cos(u)+.14128*std::cos(2*u)+.01168*std::cos(3*u);
                total+=(*coefficients)[r*width+k]=w*(x==0?cutoff:std::sin(cutoff*a)/a);
            }
            for (unsigned k=0;k<width;++k) (*coefficients)[r*width+k]/=total;
        }
        // Bound the absolute sum of each phase by 2*width for replay.
        for (double x:*coefficients) detail::require(std::abs(x)<=2.);
        return std::shared_ptr<const std::vector<double>>(std::move(coefficients));
    };
    if (p==15) {
        static const auto down=build(15,16);
        taps=down;
    } else if (p==1001) {
        static const auto fractional=build(1001,960);
        taps=fractional;
    } else {
        static const auto up=build(25,24);
        taps=up;
    }
}
unsigned RateConverter::process(std::span<const float> in,unsigned phase,std::span<float> out,bool discard) noexcept {
    if (phase>=5 || in.size()%channels || in.size()<width*channels || in.size()>8192*channels) return 0;
    const unsigned n=unsigned(in.size()/channels);
    if (n%64) return 0;
    const unsigned remainder=(n*phase*p)%q;
    const unsigned m=(n*p+remainder)/q;
    if (out.size()<m*channels) return 0;
    if (p==q) {
        std::copy(in.begin(),in.end(),out.begin());
        return m;
    }
    // No output feeds the FIR. Validate even discarded frames, and take
    // the normal path if a dot product could overflow binary32.
    auto bounded=[](float x) {return std::abs(x)<=std::numeric_limits<float>::max()/(4*width);};
    if (discard && std::all_of(in.begin(),in.end(),bounded) &&
        std::all_of(history.begin(),history.end(),bounded)) {
        std::copy(in.end()-history.size(),in.end(),history.begin());
        std::fill_n(out.begin(),m*channels,0.f);
        return m;
    }
    for (unsigned i=0;i<m;++i) {
        const unsigned time=i*q+p-remainder;
        const unsigned start=time/p;
        const auto coeff=taps->data()+width*(time%p);
        const unsigned prefix=width-std::min(start,width);
        const unsigned offset=start>width?start-width:0;
        double sum[128];
        std::fill_n(sum,channels,0.);
        auto dot=[&](const float* src,unsigned begin,unsigned end) {
            for (unsigned k=begin;k<end;++k)
                for (unsigned c=0;c<channels;++c) sum[c]+=coeff[k]*(*src++);
        };
        if (prefix) dot(history.data()+start*channels,0,prefix);
        dot(in.data()+offset*channels,prefix,width);
        for (unsigned c=0;c<channels;++c) {
            const float value=float(sum[c]);
            if (!std::isfinite(value)) return 0;
            out[i*channels+c]=value;
        }
    }
    std::copy(in.end()-history.size(),in.end(),history.begin());
    return m;
}
}
