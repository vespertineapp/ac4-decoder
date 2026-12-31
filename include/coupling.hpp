#pragma once
#include "aspx.hpp"

namespace ac4 {
class AcplTables {
    friend class JointChannelReader;
    std::array<detail::Prefix,12> joint;
    friend class AcplState;
    friend class Decorrelator;
    std::array<detail::Prefix,24> books;
    unsigned map[64][4]{};
    struct Region {
        unsigned end,lag,order;
        double coefficients[8][3]{};
    } region[3]{};
    unsigned scale[2][33]{};
    double alpha[2][33]{},beta[2][9][9]{};
public:
    static constexpr unsigned packSize=8124;
    explicit AcplTables(Bytes data);
};
using Parameters=std::array<double,11>;
using AcplSet=std::array<Parameters,64>;
struct AcplControl {
    unsigned count{},times[2]{};
    bool steep{};
    size_t endBit{};
    AcplSet values[2]{};
};
class AcplState {
    std::array<std::array<int,15>,11> prior{};
    bool ready{};
public:
    AcplControl read(const AcplTables&,Bytes,size_t,const ExtensionConfig&,unsigned slots);
};
class Decorrelator {
    std::array<QmfSlot,15> x{};
    std::array<QmfSlot,8> y{};
    unsigned ix{},iy{};
    std::array<double,15> peak{},smooth{},diff{};
public:
    QmfSlot process(const AcplTables&,const QmfSlot&,unsigned variant);
};
class AcplSynthesis {
    AcplSet previous{};
    std::array<Decorrelator,3> filters;
public:
    void pair(const AcplTables&,const AcplControl&,QmfFrame& a,QmfFrame& b,
              unsigned slots,unsigned start,unsigned variant);
    void field(const AcplTables&,const AcplControl&,std::span<QmfFrame>,unsigned slots);
};
}
