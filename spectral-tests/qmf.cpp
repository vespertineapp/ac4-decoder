#include "check.hpp"
#include "qmf.hpp"
#include <algorithm>
#include <bit>
#include <fstream>
#include <numbers>
#include <cmath>
using namespace test;
namespace {
using C=std::complex<double>;
using Signal=std::vector<double>;
constexpr double pi=std::numbers::pi;
Data window() {
    std::ifstream f(".build/qmf",std::ios::binary);
    CHECK(bool(f));
    return Data(std::istreambuf_iterator<char>(f),{});
}
double coeff(const Data& w,unsigned i) {
    uint64_t u=0;
    for (unsigned j=0;j<8;++j) u=u*256+w.at(8*i+j);
    return std::bit_cast<double>(u);
}
}

TEST(qmf_direct_matrices) {
    auto w=window();
    QmfPlan plan(w);
    QmfBank bank;
    Signal input(18*64);
    for (size_t j=0;j<input.size();++j)
        input[j]=std::sin(.052*j)+.3*std::cos(1.2*j)-.2*std::sin(2.7*j);
    std::array<QmfSlot,18> slots{};
    double peak=0;
    for (int t=0;t<18;++t) {
        auto& q=slots[t];
        bank.analyze(plan,std::span(input).subspan(64*t,64).first<64>(),q);
        for (unsigned k=0;k<64;++k) {
            C exact{};
            for (int j=0;j<std::min(640,64*(t+1));++j) {
                const double a=pi*(k+.5)*((j%128)-.5)/64;
                exact+=coeff(w,j)*input[64*t+63-j]*C(std::cos(a),std::sin(a));
            }
            peak=std::max(peak,std::abs(q[k]-exact));
            CHECK(std::abs(q[k]-exact)<1e-10);
            q[k]=C(std::sin(.003*(1+k)*(t+5)),std::cos(.06*(k+t)));
        }
        std::array<double,64> out{};
        bank.synthesize(plan,q,out);
        for (int j=0;j<64;++j) {
            double exact=0;
            for (int age=0;age<=std::min(t,9);++age) {
                for (unsigned k=0;k<64;++k) {
                    const double a=pi*(k+.5)*(j+64*(age%2)-127.5)/64;
                    const auto z=slots[t-age][k];
                    exact+=coeff(w,age*64+j)*(z.real()*std::cos(a)-z.imag()*std::sin(a))/64;
                }
            }
            peak=std::max(peak,std::abs(out[j]-exact));
            CHECK(std::abs(out[j]-exact)<1e-10);
        }
    }
    std::printf("QMF direct matrix peak error %.9g\n",peak);
}

TEST(qmf_alignment_and_reconstruction) {
    QmfPlan plan(window());
    std::ifstream expected(".build/alignments");
    unsigned n,delay,control,cases=0;
    while (expected>>n>>delay>>control) {
        AlignedQmf bank(n);
        CHECK(bank.controlFrames()==control);
        CHECK(bank.signalDelay()==delay);
        const unsigned count=n*10;
        Signal input(count),out(count);
        input[63]=1;
        const unsigned totalDelay=delay+577+384;
        double rms=0,maxError=0;
        for (unsigned j=2*n;j<6*n;++j)
            input[j]=.27*std::sin(.13*j)+.2*std::cos(.0035*j)+.12*std::sin(2.3*j);
        for (unsigned j=0;j<count;j+=n)
            CHECK(bank.process(plan,std::span(input).subspan(j,n),std::span(out).subspan(j,n)));
        const auto peak=unsigned(std::max_element(out.begin(),out.end())-out.begin());
        for (unsigned j=0;j<count;++j) {
            const auto error=std::abs(out[j]-(j<totalDelay?0:input[j-totalDelay]));
            rms+=error*error;
            maxError=std::max(maxError,error);
        }
        rms=std::sqrt(rms/count);
        std::printf("QMF length %u, control %u, aligned peak lag %u, gain %.10f, RMS %.9g, peak error %.9g\n",
                    n,control,peak-63,out[peak],rms,maxError);
        CHECK(peak==63+totalDelay);
        CHECK(maxError<.01 && rms<.001);
        bank.reset();
        std::fill_n(input.begin(),n,0);
        CHECK(bank.process(plan,std::span(input).first(n),std::span(out).first(n)));
        for (unsigned j=0;j<n;++j) CHECK(out[j]==0);
        ++cases;
    }
    CHECK(cases==15);
}
TEST(qmf_damage) {
    auto w=window();
    for (unsigned j=0;j<w.size();++j)
        rejects([&]{QmfPlan p(Bytes(w).first(j));});
    unsigned seed=42;
    for (unsigned j=0;j<256;++j) {
        auto alt=w;
        if (j%2) alt[(73*j)%w.size()]^=1<<((j/2)%8);
        else for (auto& b:alt) {seed=1664525u*seed+1013904223u; b=seed>>24;}
        try {QmfPlan probe(alt);} catch (Error) {}
    }
    w[0]=255;
    rejects([&]{QmfPlan invalid(w);});
    for (unsigned n:{0u,64u,2047u,8192u,~0u}) rejects([&]{AlignedQmf invalid(n);});
    AlignedQmf bank(2048);
    QmfPlan plan(window());
    Signal x(2048,0);
    CHECK(!bank.process(plan,std::span(x).first(1024),x));
    x[1024]=NAN;
    CHECK(!bank.process(plan,x,x));
}

TEST(qmf_impulse_phases) {
    QmfPlan plan(window());
    double ripple=0,leak=0;
    for (unsigned phase=0;phase<64;++phase) {
        QmfBank bank;
        for (unsigned t=0;t<21;++t) {
            QmfSlot slot;
            std::array<double,64> x{};
            if (!t) x[phase]=1;
            bank.analyze(plan,x,slot);
            bank.synthesize(plan,slot,x);
            for (unsigned j=0;j<64;++j) {
                if (64*t+j==577+phase) ripple=std::max(ripple,std::abs(x[j]-1));
                else leak=std::max(leak,std::abs(x[j]));
            }
        }
    }
    std::printf("QMF 64 phases, delay 577, peak gain error %.10g, maximum sidelobe %.10g\n",
                ripple,leak);
    CHECK(ripple<1e-4 && leak<1e-3);
}
