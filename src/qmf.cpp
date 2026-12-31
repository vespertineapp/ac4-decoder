#include "qmf.hpp"
#include "bits.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

namespace ac4 {
using detail::require;
QmfPlan::QmfPlan(Bytes w) {
    require(w.size()==640*8);
    detail::Bits b(w);
    for (auto& x:prototype) {
        const uint64_t hi=b.get(32);
        x=std::bit_cast<double>((hi<<32)|b.get(32));
        require(std::abs(x)<=1);
    }
    constexpr auto unit=std::numbers::pi/128;
    for (unsigned i=0;i<128;++i) {
        phase[i]=std::polar(1.,unit*i);
        unsigned r=0;
        for (unsigned j=0;j<7;++j) r=r*2+((i>>j)&1);
        reverse[i]=r;
        if (i<64) {
            output[i]=std::polar(1.,-unit*(i+.5));
            input[i]=std::polar(1./64,-255*unit*(i+.5));
        }
    }
}

// Positive-sign transform with half-bin rotations outside the butterflies.
void QmfPlan::positive(std::array<C,128>& x) const noexcept {
    for (unsigned i=0;i<128;++i) if (i<reverse[i]) std::swap(x[i],x[reverse[i]]);
    for (unsigned step=1;step<128;step*=2) {
        for (unsigned base=0;base<128;base+=step*2) {
            for (unsigned j=0;j<step;++j) {
                const auto a=x[base+j],b=x[base+j+step]*phase[j*128/step];
                x[base+j]=a+b;
                x[base+j+step]=a-b;
            }
        }
    }
}

void QmfBank::analyze(const QmfPlan& plan,std::span<const double,64> in,QmfSlot& out) noexcept {
    std::copy_backward(samples.begin(),samples.end()-64,samples.end());
    std::reverse_copy(in.begin(),in.end(),samples.begin());
    std::array<std::complex<double>,128> buffer;
    for (unsigned j=0;j<128;++j) {
        double v=0;
        for (unsigned k=j;k<640;k+=128) v+=samples[k]*plan.prototype[k];
        buffer[j]=v*plan.phase[j];
    }
    plan.positive(buffer);
    for (unsigned j=0;j<64;++j) out[j]=buffer[j]*plan.output[j];
}

void QmfBank::synthesize(const QmfPlan& plan,const QmfSlot& in,std::span<double,64> out) noexcept {
    std::copy_backward(history.begin(),history.end()-128,history.end());
    std::array<std::complex<double>,128> buffer{};
    for (unsigned k=0;k<64;++k) buffer[k]=in[k]*plan.input[k];
    plan.positive(buffer);
    for (unsigned j=0;j<128;++j) history[j]=(buffer[j]*plan.phase[j]).real();
    for (unsigned j=0;j<64;++j) {
        double v=0;
        for (unsigned k=0;k<5;++k) {
            v+=plan.prototype[128*k+j]*history[256*k+j];
            v+=plan.prototype[128*k+64+j]*history[256*k+192+j];
        }
        out[j]=v;
    }
}

AlignedQmf::AlignedQmf(unsigned n):length(n) {
    require(n==2048 || n==1920 || n==1536 || n==1024 || n==960 || n==768 || n==512 || n==384);
    frames=n>=1536 ? 1 : n>=768 ? 2 : 4;
    lag=n*frames-n/2-(frames==1?672:480);
    require(lag && lag<=delay.size());
}

void AlignedQmf::reset() noexcept {
    bank={};
    delay.fill(0);
    pending.fill({});
    pos=head=0;
}

bool AlignedQmf::analysis(const QmfPlan& plan,std::span<const double> in,
                          std::span<QmfSlot> out) noexcept {
    if (in.size()!=length || out.size()!=length/64) return false;
    for (double x:in) if (!(std::abs(x)<=1e100)) return false;
    std::array<double,64> block;
    unsigned i=0;
    for (auto& slot:out) {
        for (auto& x:block) {
            x=delay[pos];
            delay[pos]=in[i++];
            if (++pos==lag) pos=0;
        }
        bank.analyze(plan,block,slot);
    }
    return true;
}

bool AlignedQmf::align(std::span<QmfSlot> in,unsigned delayed) noexcept {
    if ((delayed!=0 && delayed!=3 && delayed!=6) || in.size()!=length/64) return false;
    if (delayed==6) return true;
    head%=6-delayed;
    for (auto& slot:in) {
        std::swap(slot,pending[head]);
        if (++head==6-delayed) head=0;
    }
    return true;
}

bool AlignedQmf::synthesis(const QmfPlan& plan,std::span<const QmfSlot> in,
                           std::span<double> out,unsigned delayed) noexcept {
    if ((delayed!=0 && delayed!=3 && delayed!=6) || out.size()!=length || in.size()!=length/64) return false;
    for (const auto& slot:in) for (auto x:slot)
        if (!(std::abs(x.real())<=1e110 && std::abs(x.imag())<=1e110)) return false;
    for (const auto& slot:in) {
        if (delayed==6) bank.synthesize(plan,slot,out.first<64>());
        else {
            head%=6-delayed;
            bank.synthesize(plan,pending[head],out.first<64>());
            pending[head]=slot;
            if (++head==6-delayed) head=0;
        }
        out=out.subspan(64);
    }
    return true;
}

bool AlignedQmf::process(const QmfPlan& plan,std::span<const double> in,
                         std::span<double> out) noexcept {
    if (out.size()!=length) return false;
    QmfFrame scratch;
    auto slots=std::span(scratch).first(length/64);
    return analysis(plan,in,slots) && synthesis(plan,slots,out);
}
}
