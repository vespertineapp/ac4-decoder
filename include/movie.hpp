#pragma once
#include "ac4.hpp"
#include "vespertine_ac4.h"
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
    // Validated against the DSI and sample table. Carry the clock into
    // Timeline so a callback source need not serve the same headers twice.
    bool sourceChange{};
    uint16_t sequence{}, samples{};
    uint8_t phase{};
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
    uint32_t editScale=0; // mvhd ticks per second
};
// One local, unencrypted AC-4 track. All offsets refer to the supplied file.
enum class SyncPolicy { strict,fromToc };
Movie movie(Bytes file,SyncPolicy policy=SyncPolicy::strict);
// For a complete seekable MP4. Validate box metadata and all raw frame
// clocks here. The player parses the first TOC at open and the rest on use.
// Failed callbacks throw VAC4_IO.
Movie movieReader(const VAC4Reader&,SyncPolicy policy=SyncPolicy::strict);
// Catalogue only. Check the sample table, media ranges and first clock
// without requesting data from subsequent access units.
Sample firstMovieSample(const VAC4Reader&);
}
