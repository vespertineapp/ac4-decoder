#pragma once
#include "ac4.hpp"
#include <atomic>
#include <bit>
namespace ac4 {
// One producer, one consumer. Construct and retire off the render thread.
// Both methods return sample times. Retry any unaccepted input on the producer.
class PcmRing {
    static_assert(std::atomic<uint64_t>::is_always_lock_free);
    const unsigned width,capacity;
    std::vector<float> data;
    alignas(128) std::atomic<uint64_t> writeIndex{};
    alignas(128) std::atomic<uint64_t> readIndex{};
public:
    PcmRing(unsigned channels,unsigned frames):width(channels),capacity(frames) {
        if (!width || width>128 || !std::has_single_bit(frames)) throw Error::malformed;
        if (frames>(1u<<24)/width) throw Error::limit;
        data.resize(size_t(width)*frames);
    }
    unsigned offer(std::span<const float>) noexcept;
    // Always clears the unused part of a block, including on underrun.
    unsigned process(std::span<float>) noexcept;
};
}
