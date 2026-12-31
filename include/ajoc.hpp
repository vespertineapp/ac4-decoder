#pragma once
#include "coupling.hpp"
namespace ac4 {
class AjocTables {
    friend class AjocReader;
    detail::Prefix books[2][2][3];
    unsigned groups[64][8]{};
public:
    static constexpr unsigned packSize=4796;
    explicit AjocTables(Bytes);
};
using AjocBand=std::array<double,64>;
struct AjocPoint {
    unsigned start{},duration{};
    std::vector<AjocBand> matrix;
};
struct AjocDialogue {
    unsigned object{};
    std::array<double,16> downmix{};
};
struct AjocPacket {
    unsigned inputs{},outputs{},decorrelators{},enabled{},maximum{};
    std::vector<AjocPoint> points;
    std::vector<AjocDialogue> dialogue;
    size_t endBit{};
};
class AjocReader {
    std::vector<std::array<int,23>> previous;
    std::vector<AjocDialogue> dialogue;
    unsigned maximum{},inputs{},outputs{};
public:
    AjocPacket read(detail::Bits&,const AjocTables&,unsigned m,unsigned n,unsigned slots,bool independent);
};
class AjocSynthesis {
    std::vector<AjocBand> current,step;
    std::vector<Decorrelator> filters;
    unsigned remaining{},inputs{},outputs{};
    std::vector<std::array<double,16>> previousMix;
    void ramp(const AjocPacket&,const AjocPoint&,double boost);
public:
    std::vector<QmfFrame> core(const AjocPacket&,std::span<const QmfFrame>,unsigned slots,double dialogueDb);
    std::vector<QmfFrame> apply(const AjocPacket&,const AcplTables&,std::span<const QmfFrame>,
                                unsigned slots,double dialogueDb=0);
};
}
