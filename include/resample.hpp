#pragma once
#include "ac4.hpp"
#include <memory>
namespace ac4 {
class RateConverter {
    static constexpr unsigned width=256;
    unsigned p=1,q=1,channels;
    // Phase coefficients are immutable across exact and preview traversals.
    std::shared_ptr<const std::vector<double>> taps;
    std::vector<float> history;
public:
    RateConverter(unsigned index,unsigned count);
    unsigned delay() const noexcept {return p==q ? 0 : width/2;}
    // Non-overlapping interleaved buffers. Returns sample times or zero on failure.
    // For discarded replay only, allow silent output with identical next state.
    unsigned process(std::span<const float>,unsigned phase,std::span<float>,bool discard=false) noexcept;
};
}
