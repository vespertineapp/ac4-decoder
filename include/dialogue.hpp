#pragma once
#include "dynamics.hpp"
namespace ac4 {
struct DialogueFrame {
    unsigned method{},maximum{},count{},route[3]{};
    double pan[3]{};
    double param[3][64]{};
    unsigned bands{};
    double share{};
    bool mid{};
};
class DialogueReader {
    struct State {
        int value[3][8]{};
        double share{};
        bool mid{};
    } primary,secondary;
    unsigned mask{},method{},maximum{};
    double pan[3]{};
    bool ready{};
    DialogueFrame parse(detail::Bits&,const ToolTables&,unsigned mode,bool independent,bool copy);
public:
    DialogueFrame read(detail::Bits&,const ToolTables&,unsigned mode,bool independent,bool reduced=false);
};
struct CoreDialogue {
    struct Grid {
        unsigned count{},times[2]{};
        bool steep{};
        std::array<double,64> values[2]{};
    };
    Grid grid[2];
    std::vector<QmfFrame> input;
};
class DialogueSynthesis {
    struct Matrix {
        double a[3][6]{};
    };
    std::array<Matrix,64> last{};
    std::array<std::array<double,64>,2> weights{};
    static Matrix targetMatrix(const DialogueFrame&,unsigned band,double excess);
public:
    void applyCore(const DialogueFrame&,std::span<QmfFrame>,unsigned slots,double requested,const CoreDialogue&);
    void apply(const DialogueFrame&,std::span<QmfFrame>,unsigned slots,double requested,
               std::span<const QmfFrame> isolated={});
};
}
