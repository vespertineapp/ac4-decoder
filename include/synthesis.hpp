#pragma once
#include "ac4.hpp"
#include <complex>

namespace ac4 {
// One channel. Construct off the render thread. Each process call consumes
// N reordered spectral lines and emits N time samples at the internal rate.
class Synthesis {
    using Complex = std::complex<double>;
    struct Plan {
        unsigned n;
        std::vector<double> left;
        std::vector<Complex> shift, root;
    };
    unsigned full{}, previous{};
    std::vector<Plan> plans;
    std::vector<double> history, time;
    std::vector<Complex> input, output;
public:
    Synthesis(unsigned frameLength, unsigned sampleHz);
    void reset() noexcept;
    bool process(std::span<const double> lines, std::span<double> pcm) noexcept;
};
}
