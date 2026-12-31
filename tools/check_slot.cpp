// QMF synthesis experiment for coherent A-SPX copies. No input media.
// Build with the include, src and cli search paths and link libac4.
#include "qmf.hpp"
#include "input.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numbers>
namespace {
using namespace ac4;
using C=std::complex<double>;
using Response=std::array<C,641>;
Response basis(const QmfPlan& plan,unsigned band) {
    Response response{};
    for (unsigned axis=0;axis<2;++axis) {
        QmfBank bank;
        for (unsigned t=0;t<10;++t) {
            QmfSlot q{};
            if (!t) q[band]=axis?C(0,1):C(1,0);
            std::array<double,64> x{};
            bank.synthesize(plan,q,x);
            // The two real impulse responses recover the complex kernel.
            for (unsigned i=0;i<64;++i) response[t*64+i]+=axis?C(0,-x[i]):C(x[i],0);
        }
    }
    return response;
}
double relative(const std::array<double,64>& x) {
    double sum=0;
    for (unsigned i=1;i<64;++i) sum+=x[i];
    return std::sqrt(63*x[0]/sum);
}
}
int main() try {
    QmfPlan plan(cli::readInput(".build/qmf",5120));
    double worst=0;
    for (unsigned shift:{8,16,24,32}) {
        std::array<double,64> coherent{},independent{},opposed{};
        for (unsigned k=2;k<10;++k) {
            auto low=basis(plan,k),high=basis(plan,k+shift);
            C l{},h{};
            for (unsigned i=0;i<low.size();++i) {
                // I 5.7.4.2, equation from the ratio of columns in 66.
                double angle=std::numbers::pi*shift*(2.*(i%64)+1.)/128.;
                worst=std::max(worst,std::abs(high[i]-low[i]*std::polar(1.,angle)));
                const auto a=low[i]-l,b=high[i]-h;
                coherent[i%64]+=std::norm(a+b);
                independent[i%64]+=std::norm(a)+std::norm(b);
                opposed[i%64]+=std::norm(a-b);
                l=low[i];
                h=high[i];
            }
        }
        auto plus=relative(coherent),power=relative(independent),minus=relative(opposed);
        std::printf("shift %u coherent %.8f independent %.8f opposite %.8f\n",shift,plus,power,minus);
        if (!(plus>power && power>minus && std::abs(power-1)<.001)) return 1;
    }
    std::printf("maximum complex rotation error %.5g\n",worst);
    return worst<1e-12?0:1;
} catch (...) {return 2;}
