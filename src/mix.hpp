#pragma once
#include "bits.hpp"
#include "metadata.hpp"
#include <cmath>
namespace ac4::detail {
using Route=std::array<double,24>;
std::vector<float> coreSpeakers(std::span<const float>,unsigned mode,const MixInfo&,
                                bool height,double gain);
Route pan(unsigned index,unsigned count,bool legacyDialogue=false,bool widePair=false);
struct ChannelOrder {
    std::array<Anchor,24> speakers{};
    unsigned size{},mode{};
    uint32_t mask{};
    explicit ChannelOrder(unsigned);
    unsigned column(Anchor) const;
    Route position(unsigned angle,bool legacy=false) const;
};
ChannelOrder dryOrder(const Frame&,const Presentation&);
uint32_t activeColumns(const Frame&,const Presentation&,const ChannelOrder&);
inline double customGain(Bits& b,bool first=false) {
    unsigned c=b.get(3);
    if (c==7) return 0.;
    return std::exp2(first?(2.-c)/4:-(c>4?2.*c-4:c)/4.);
}
inline Downmix::Route customRoute(Bits& b,bool back) {
    unsigned speaker=b.flag()?0u:(!back || b.flag())?3u:5u;
    return {speaker,customGain(b)};
}
Metadata objectMetadataPrefix(Bits&);
void coefficients(Bits&,MixInfo&,bool bass,bool legacy);
}
