#pragma once
#include "bits.hpp"
namespace ac4::detail {
Frame readClock(Bytes,const Frame* previous);
Frame readToc(Bits bits,unsigned packetSize,const Frame* previous);
void presentations(Bits& b, Frame& f, unsigned count);
unsigned presentationIndex(const Frame&,std::optional<unsigned> index,std::optional<unsigned> id);
void validateReferences(const Frame& f);
// Both frames must already have passed reference validation.
bool sameRoute(const Frame& first,const Frame& next,unsigned presentation);
}
