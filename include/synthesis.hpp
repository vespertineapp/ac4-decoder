#pragma once
#include "ac4.hpp"
#include <complex>

namespace ac4 {
// One channel. Construct off the render thread. Each process call consumes
// N reordered spectral lines and emits N time samples at the internal rate.
class Synthesis {
    using Complex = std::complex<double>;
    struct Plan {
        unsigned n{},odd{};
        std::vector<double> left;
        std::vector<Complex> shift,root;
        std::vector<uint16_t> order;
        void build(unsigned length,double alpha);
        void inverse(Complex* x) const noexcept;
    };
    unsigned full{}, previous{};
    std::span<const Plan> plans;
    std::vector<double> history;
    std::vector<Complex> output;
public:
    Synthesis(unsigned frameLength, unsigned sampleHz);
    void reset() noexcept;
    bool process(std::span<const double> lines, std::span<double> pcm) noexcept;
};
}
