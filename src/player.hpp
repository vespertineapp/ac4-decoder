#pragma once
#include "vespertine_ac4.h"
#include <array>
#include <memory>

namespace ac4 {class Timeline;}
struct VAC4Decoder {
    VAC4Info info{};
    std::array<VAC4Speaker,24> order{};
    std::unique_ptr<ac4::Timeline> timeline;
    std::unique_ptr<float[]> pcm;
    uint64_t position{},start{};
    size_t ready{};
    bool rendered{},approximate{};
};
