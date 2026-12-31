#pragma once
#include "ac4.hpp"
namespace ac4 {
struct Description {
    unsigned version{}, config{}, compatibility{};
    std::optional<unsigned> id, channelMode;
    bool understood{}, enabled{true}, preVirtualized{}, immersive{};
    unsigned channels{};
};
struct Dsi {
    unsigned version{}, bitstreamVersion{}, baseHz{}, rate{};
    std::optional<unsigned> program;
    std::vector<Description> presentations;
};
Dsi dac4(Bytes body);
// Returns no index for missing, ambiguous or disabled presentations.
std::optional<unsigned> match(const Description& selected, const Frame& f);
}
namespace ac4 {
struct Sample {
    uint64_t offset;
    unsigned size, delta;
    bool independent;
};
// A single rate-one edit expressed in base-rate PCM sample times.
struct MediaEdit {
    uint64_t start,length;
    bool empty{};
};
struct Movie {
    Dsi info;
    unsigned timescale{};
    std::vector<Sample> samples;
    unsigned repaired{};
    // Compatibility view for exactly one nonempty edit.
    std::optional<MediaEdit> edit;
    std::vector<MediaEdit> edits;
};
// One local, unencrypted AC-4 track. All offsets refer to the supplied file.
enum class SyncPolicy { strict,fromToc };
Movie movie(Bytes file,SyncPolicy policy=SyncPolicy::strict);
}
