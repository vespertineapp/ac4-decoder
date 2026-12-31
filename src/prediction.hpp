#pragma once
#include <complex>
#include <cmath>

namespace ac4::detail {
using PredictionTap=std::complex<double>;
struct Prediction {PredictionTap a{},b{};};
template<class Sample>
Prediction predict(Sample x,unsigned n) {
    double u=0,v=0;
    PredictionTap r{},s{},p{};
    for (unsigned j=4;j<4+n;j+=2) {
        const auto y=x(j),a=x(j-2),b=x(j-4);
        u+=std::norm(a); v+=std::norm(b);
        r+=y*std::conj(a); s+=y*std::conj(b); p+=a*std::conj(b);
    }
    const double den=v*u-std::norm(p)/(1+std::ldexp(1.,-20));
    const PredictionTap b=den==0?PredictionTap{}:(r*p-s*u)/den;
    // I 5.7.6.4.1.3. Enforce orthogonality to the first delay after
    // computing the regularized second tap. See PROVENANCE.md.
#ifdef VAC4_TEST_PRINTED_ALPHA0
    const PredictionTap a=u==0?PredictionTap{}:(-r+b*std::conj(p))/u;
#else
    const PredictionTap a=u==0?PredictionTap{}:(-r-b*std::conj(p))/u;
#endif
    if (!(std::abs(a)<4 && std::abs(b)<4)) return {};
    return {a,b};
}

}
