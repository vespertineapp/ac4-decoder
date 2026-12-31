// Measurement tool. All inputs are little-endian float32 at 48 kHz.
// The manifest uses the column assignments described in measurements.md.
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <numeric>
#include <stdexcept>
#include <vector>

namespace {
using Complex = std::complex<double>;
constexpr unsigned N = 8192, frames = 1440000;
constexpr double pi = std::numbers::pi;
using Spectrum = std::array<Complex,N>;

void fft(Spectrum& x) {
    static const auto roots = [] {
        std::array<Complex,N/2> result;
        for (unsigned k=0;k<N/2;++k) result[k]=std::polar(1.,-2*pi*k/N);
        return result;
    }();
    for (unsigned i=1,j=0;i<N;++i) {
        unsigned b=N/2;
        while (j&b) { j^=b; b>>=1; }
        j^=b;
        if (j>i) std::swap(x[i],x[j]);
    }
    for (unsigned size=2;size<=N;size*=2) {
        for (unsigned i=0;i<N;i+=size) {
            for (unsigned k=0;k<size/2;++k) {
                Complex a=x[i+k], b=x[i+k+size/2]*roots[k*(N/size)];
                x[i+k]=a+b;
                x[i+k+size/2]=a-b;
            }
        }
    }
}
std::vector<float> samples(const std::string& path,unsigned channels) {
    std::ifstream file(path,std::ios::binary);
    std::vector<float> pcm(frames*channels);
    if (!file.read(reinterpret_cast<char*>(pcm.data()),pcm.size()*4))
        throw std::runtime_error("short input");
    for (float x:pcm) if (!std::isfinite(x)) throw std::runtime_error("nonfinite sample");
    return pcm;
}
struct Bin {
    double test{},reference{},cross{},difference{};
    void add(Complex x,Complex y) {
        test+=std::norm(x);
        reference+=std::norm(y);
        cross+=std::real(x*std::conj(y));
        difference+=std::norm(x-y);
    }
    double residual(double ratio) const {
        // Expand around unity to preserve precision in the passband.
        double d=ratio-1;
        return difference+d*(2*(test-cross)+d*test);
    }
};
using Bins = std::array<Bin,N/2>;
Bins measure(unsigned channels,bool converted,const std::string& trial,const std::string& target) {
    std::vector<unsigned> map;
    switch (channels) {
        case 2: map={0,1}; break;
        case 6: map={0,1,2,5,3,4}; break;
        case 10: map={0,1,2,11,3,4,5,6,9,10}; break;
        default: throw std::runtime_error("unknown layout");
    }
    auto width=channels==10?12:channels;
    auto x=samples(trial,width),y=samples(target,channels);
    if (width==12) for (unsigned n=0;n<frames;++n)
        if (x[n*12+7]!=0 || x[n*12+8]!=0) throw std::runtime_error("active rear pair");
    Bins bins{};
    Spectrum a,b;
    std::array<double,N> wx,wy;
    std::array<Complex,N/2> rotation;
    for (unsigned n=0;n<N;++n) {
        wx[n]=.5-.5*std::cos(2*pi*(n-(converted?.5:0.))/N);
        wy[n]=.5-.5*std::cos(2*pi*n/N);
    }
    for (unsigned k=0;k<N/2;++k) rotation[k]=std::polar(1.,converted?pi*k/N:0.);
    const unsigned delay=converted?97:0;
    for (unsigned t=0;t+delay+N<=frames;t+=N/2) {
        for (unsigned c=0;c<channels;++c) {
            for (unsigned n=0;n<N;++n) {
                a[n]=wx[n]*x[(t+n+delay)*width+map[c]];
                b[n]=wy[n]*y[(t+n)*channels+c];
            }
            fft(a);
            fft(b);
            for (unsigned k=0;k<N/2;++k) bins[k].add(a[k]*rotation[k],b[k]);
        }
    }
    return bins;
}
double db(double power) { return 10*std::log10(power); }
}

int main() try {
    // Fit one nonnegative real amplitude per bin on the training row.
    // The common phase is fixed in advance. Freeze the curve for all tests.
    std::array<double,N/2> response{};
    std::string name,trial,target;
    unsigned channels,converted;
    bool training=true;
    std::cout<<"pair\tconverted\tfull_dB\tbelow_20k_dB\tcommon_curve_dB\thigh_error_removed_pct\t22001.95_dB\t22125_dB\n";
    while (std::cin>>name>>channels>>converted>>std::quoted(trial)>>std::quoted(target)) {
        auto bins=measure(channels,converted,trial,target);
        double total=0,before=0,low=0,after=0,high=0;
        for (auto& b:bins) total+=b.reference;
        if (!total || (training && !converted)) return 1;
        for (unsigned k=0;k<N/2;++k) {
            auto& b=bins[k];
            if (training) response[k]=b.test>total*1e-15?std::max(0.,b.cross/b.test):1.;
            before+=b.difference;
            after+=b.residual(response[k]);
            if (k*48000<N*20000) low+=b.difference;
            else high+=b.residual(response[k]);
        }
        std::cout<<std::fixed<<std::setprecision(6)<<name<<'\t'<<converted
                 <<'\t'<<db(before/total)<<'\t'<<db(low/total)<<'\t'<<db(after/total)
                 <<'\t';
        if (converted && before>low) std::cout<<100*(1-high/(before-low));
        else std::cout<<"NA";
        for (unsigned k:{3755u,3776u}) {
            auto& b=bins[k];
            if (b.reference>1e-11*total) std::cout<<'\t'<<db(b.reference/b.test);
            else std::cout<<"\tNA";
        }
        std::cout<<std::endl;
        training=false;
    }
    return training || !std::cin.eof();
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
