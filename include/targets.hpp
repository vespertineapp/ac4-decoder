#pragma once
#include "bits.hpp"
namespace ac4 {
enum class Device { stereo, surround, height, portable };
struct ObjectChoice {
    bool active{};
    unsigned index{};
};
struct Target {
    unsigned level{},devices{};
    std::optional<double> duckDb,correction;
    std::vector<ObjectChoice> streams;
};
struct TargetPlan {
    std::vector<uint8_t> name;
    std::vector<Target> targets;
    unsigned select(Device) const;
    double gain(Device) const;
};
class TargetReader {
    std::vector<uint8_t> label,pending;
    unsigned chunks{};
public:
    TargetPlan read(detail::Bits&,unsigned streams);
};
}
