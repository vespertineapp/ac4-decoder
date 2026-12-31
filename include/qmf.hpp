#pragma once
#include "ac4.hpp"
#include <array>
#include <complex>

namespace ac4 {
using QmfSlot=std::array<std::complex<double>,64>;
using QmfFrame=std::array<QmfSlot,32>;
class QmfPlan {
    using C=std::complex<double>;
    friend class QmfBank;
    std::array<double,640> prototype;
    std::array<unsigned,128> reverse;
    std::array<C,128> phase;
    QmfSlot output,input;
    void positive(std::array<C,128>& x) const noexcept;
public:
    explicit QmfPlan(Bytes window);
};
class QmfBank {
    std::array<double,640> samples{};
    std::array<double,1280> history{};
public:
    void analyze(const QmfPlan&,std::span<const double,64>,QmfSlot&) noexcept;
    void synthesize(const QmfPlan&,const QmfSlot&,std::span<double,64>) noexcept;
};

class AlignedQmf {
    QmfBank bank;
    std::array<double,1312> delay{};
    std::array<QmfSlot,6> pending{};
    unsigned length,frames,lag,pos{},head{};
public:
    explicit AlignedQmf(unsigned baseLength);
    void reset() noexcept;
    unsigned controlFrames() const noexcept { return frames; }
    unsigned signalDelay() const noexcept { return lag; }
    bool analysis(const QmfPlan&,std::span<const double>,std::span<QmfSlot>) noexcept;
    // Complete the six slots of signal alignment before combining independent banks.
    bool align(std::span<QmfSlot>,unsigned delayed) noexcept;
    bool synthesis(const QmfPlan&,std::span<const QmfSlot>,std::span<double>,unsigned delayed=0) noexcept;
    bool process(const QmfPlan&,std::span<const double>,std::span<double>) noexcept;
};
}
