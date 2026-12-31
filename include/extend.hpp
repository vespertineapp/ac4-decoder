#pragma once
#include "aspx.hpp"

namespace ac4 {
// One decoded channel. The caller applies companding between prepare and
// render. Both calls run off the audio thread.
class AspxSynthesis {
    std::array<QmfSlot,6> tail{},overhang{};
    std::array<QmfSlot,4> predict{};
    std::array<QmfSlot,38> input{};
    std::array<double,5> chirps{};
    std::array<unsigned,5> modes{};
    std::array<bool,64> harmonic{};
    unsigned noise{},phase{1},slots{},delay{};
    unsigned buffered{},priorCross{},priorEnd{},skippedSlots{};
    std::vector<unsigned> priorMaster;
    bool carriedSine{};
public:
    void estimateOrigin(unsigned slots) {skippedSlots=slots;}
    std::span<QmfSlot> prepare(const QmfFrame&,unsigned count);
    void render(const AspxTables&,const ExtensionConfig&,const AspxGrid&,
                const AspxChannel&,unsigned hz,QmfFrame& output);
};
}
