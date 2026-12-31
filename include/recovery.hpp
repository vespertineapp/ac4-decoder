#pragma once
#include "ac4.hpp"
namespace ac4 {
struct AccessUnit {
    size_t offset{};
    unsigned size{},sequence{},rate{},baseHz{},phase{},samples{},missing{};
    bool independent{},discontinuity{};
};
struct RawIndex {
    std::vector<AccessUnit> frames;
    size_t discarded{},tags{};
};
bool rawPrefix(Bytes) noexcept;
size_t tagBytes(Bytes);
RawIndex scanRaw(Bytes,bool recover=false);
}
