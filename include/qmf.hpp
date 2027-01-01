#pragma once
#include "ac4.hpp"
#include <array>
#include <complex>

namespace ac4 {
using QmfSlot=std::array<std::complex<double>,64>;
using QmfFrame=std::array<QmfSlot,32>;
class QmfPlan {
    friend class QmfBank;
    std::array<double,640> prototype;
    struct Modulation;
    const Modulation* rotations;
public:
    explicit QmfPlan(Bytes window);
};
class QmfBank {
    std::array<std::array<double,64>,10> samples{};
    std::array<std::array<double,128>,10> history{};
    unsigned sampleHead{},historyHead{};
public:
    void analyze(const QmfPlan&,std::span<const double,64>,QmfSlot&) noexcept;
    void synthesize(const QmfPlan&,const QmfSlot&,std::span<double,64>) noexcept;
};

class AlignedQmf {
    QmfBank bank;
    std::array<double,1312> delay{};
    std::array<QmfSlot,6> pending{};
    unsigned length,frames,lag,pos{},head{};
    bool delayed(std::span<const double> in,std::array<double,2048>& out) noexcept;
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
