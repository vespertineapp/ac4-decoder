#pragma once
#include "ac4.hpp"

namespace ac4 {
struct Payload {
    Slice audio, metadata;
};
// Offsets are relative to the complete audio substream, after any reassembly.
Payload split(Bytes substream);
struct Part {
    unsigned index;
    std::vector<uint8_t> data;
};
struct Unit {
    unsigned audioRateIndex{};
    std::vector<Part> parts;
};
// Provide one complete group of raw transmission frames in stream order.
Unit assemble(std::span<const Bytes> raw, unsigned presentation);
}
