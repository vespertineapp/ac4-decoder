#pragma once
#include "ac4.hpp"
namespace ac4 {
// Check the metadata envelopes and skip unknown payloads. The payloads are
// deliberately opaque. Part I table 174 defines only the end marker.
unsigned emdfCount(Bytes);
namespace detail {
class Bits;
unsigned readEmdf(Bits&);
void validateAuxiliary(Bytes,const Frame&,const Presentation&);
}
}
