#pragma once
#include "coupling.hpp"

namespace ac4 {
struct JointControl {
    std::vector<AcplControl> controls;
    bool wide{},core{};
    size_t endBit{};
};
class JointChannelReader {
    int prior[4][7][15]{};
    unsigned channels{};
public:
    JointControl read(const AcplTables&,Bytes,size_t at,bool wide,unsigned slots);
};
class JointChannelDecoder {
    std::vector<Decorrelator> filters;
    std::vector<AcplSet> previous;
    bool core{},reduced{};
public:
    void applyCore(const AcplTables&,const JointControl&,std::span<QmfFrame>,unsigned slots);
    void apply(const AcplTables&,const JointControl&,std::span<QmfFrame>,unsigned slots);
};
}
