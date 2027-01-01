#include "qmf.hpp"
#include "bits.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

namespace ac4 {
using detail::require;
namespace {
using C=std::complex<double>;
using Column=std::array<double,64>;
struct Transform {
    std::array<double,128> re,im;

    // Positive sign, same butterfly grouping as the scalar transform.
    // Split the components so consecutive j's are independent SIMD lanes.
    template<unsigned step>
    void stage(const std::array<double,128>& wr,const std::array<double,128>& wi) noexcept {
        for (unsigned base=0;base<128;base+=step*2) {
            for (unsigned j=0;j<step;++j) {
                const auto a=base+j,b=a+step;
                // Keep products separate as in complex multiplication.
                // Contracting only one term changes the last bits on Clang.
                const double rr=re[b]*wr[step+j],ii=im[b]*wi[step+j];
                const double ri=re[b]*wi[step+j],ir=im[b]*wr[step+j];
                const double r=rr-ii,i=ri+ir;
                re[b]=re[a]-r;
                im[b]=im[a]-i;
                re[a]+=r;
                im[a]+=i;
            }
        }
        if constexpr (step<64) stage<step*2>(wr,wi);
    }
};
constexpr auto reverse=[] {
    std::array<unsigned,128> result{};
    for (unsigned i=0;i<128;++i)
        for (unsigned j=0;j<7;++j) result[i]=result[i]*2+((i>>j)&1);
    return result;
}();
}

// Only the prototype depends on the supplied table. Share the fixed
// rotations across all elements, including saved seek states.
struct QmfPlan::Modulation {
    std::array<C,128> phase;
    std::array<double,128> wr{},wi{};
    QmfSlot output,input;
    Modulation() {
        constexpr auto unit=std::numbers::pi/128;
        for (unsigned i=0;i<128;++i) {
            phase[i]=std::polar(1.,unit*i);
            if (i<64) {
                output[i]=std::polar(1.,-unit*(i+.5));
                input[i]=std::polar(1./64,-255*unit*(i+.5));
            }
        }
        for (unsigned step=1;step<128;step*=2) {
            for (unsigned j=0;j<step;++j) {
                wr[step+j]=phase[j*128/step].real();
                wi[step+j]=phase[j*128/step].imag();
            }
        }
    }
};

QmfPlan::QmfPlan(Bytes w) {
    require(w.size()==640*8);
    detail::Bits b(w);
    for (auto& x:prototype) {
        const uint64_t hi=b.get(32);
        x=std::bit_cast<double>((hi<<32)|b.get(32));
        require(std::abs(x)<=1);
    }
    static const Modulation fixed;
    rotations=&fixed;
}

void QmfBank::analyze(const QmfPlan& plan,std::span<const double,64> in,QmfSlot& out) noexcept {
    sampleHead=sampleHead?sampleHead-1:9;
    std::reverse_copy(in.begin(),in.end(),samples[sampleHead].begin());
    const auto& mod=*plan.rotations;
    Transform x;
    for (unsigned half=0;half<2;++half) {
        Column v{};
        for (unsigned age=half;age<10;age+=2) {
            const auto& row=samples[(sampleHead+age)%10];
            for (unsigned j=0;j<64;++j) v[j]+=row[j]*plan.prototype[64*age+j];
        }
        for (unsigned j=0;j<64;++j) {
            const auto k=64*half+j;
            x.re[reverse[k]]=v[j]*mod.phase[k].real();
            x.im[reverse[k]]=v[j]*mod.phase[k].imag();
        }
    }
    x.stage<1>(mod.wr,mod.wi);
    for (unsigned j=0;j<64;++j) out[j]=C(x.re[j],x.im[j])*mod.output[j];
}

void QmfBank::synthesize(const QmfPlan& plan,const QmfSlot& in,std::span<double,64> out) noexcept {
    historyHead=historyHead?historyHead-1:9;
    const auto& mod=*plan.rotations;
    Transform x;
    // The upper 64 input bins are zero, so every first butterfly has
    // a zero second input. Preserve the signs of exact zero components.
    for (unsigned k=0;k<64;++k) {
        const auto y=in[k]*mod.input[k];
        x.re[reverse[k]]=y.real()+0.;
        x.im[reverse[k]]=y.imag()+0.;
        x.re[reverse[k]+1]=y.real();
        x.im[reverse[k]+1]=y.imag();
    }
    x.stage<2>(mod.wr,mod.wi);
    auto& now=history[historyHead];
    for (unsigned j=0;j<128;++j) {
        const double rr=x.re[j]*mod.phase[j].real(),ii=x.im[j]*mod.phase[j].imag();
        now[j]=rr-ii;
    }
    Column v{};
    for (unsigned age=0;age<10;++age) {
        const auto* row=history[(historyHead+age)%10].data()+64*(age%2);
        for (unsigned j=0;j<64;++j) v[j]+=plan.prototype[64*age+j]*row[j];
    }
    std::copy(v.begin(),v.end(),out.begin());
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

bool AlignedQmf::delayed(std::span<const double> in,std::array<double,2048>& out) noexcept {
    if (in.size()!=length) return false;
    for (double x:in) if (!(std::abs(x)<=1e100)) return false;
    // The lag need not be a whole slot. Transfer a run up to each wrap.
    for (unsigned i=0;i<length;) {
        const auto n=std::min(length-i,lag-pos);
        std::copy_n(delay.begin()+pos,n,out.begin()+i);
        std::copy_n(in.begin()+i,n,delay.begin()+pos);
        pos+=n;
        if (pos==lag) pos=0;
        i+=n;
    }
    return true;
}

bool AlignedQmf::analysis(const QmfPlan& plan,std::span<const double> in,
                          std::span<QmfSlot> out) noexcept {
    std::array<double,2048> signal;
    if (out.size()!=length/64 || !delayed(in,signal)) return false;
    for (unsigned i=0;i<out.size();++i)
        bank.analyze(plan,std::span(signal).subspan(64*i).first<64>(),out[i]);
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
    std::array<double,2048> signal;
    if (out.size()!=length || !delayed(in,signal)) return false;
    // With no tools between stages, consume and reuse each pending slot.
    // The validated signal and prototype bound every bin by 640 * 1e100,
    // safely inside the 1e110 limit used for external synthesis inputs.
    for (unsigned i=0;i<length;i+=64) {
        bank.synthesize(plan,pending[head],out.subspan(i).first<64>());
        bank.analyze(plan,std::span(signal).subspan(i).first<64>(),pending[head]);
        if (++head==6) head=0;
    }
    return true;
}
}
