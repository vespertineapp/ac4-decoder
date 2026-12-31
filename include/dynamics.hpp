#pragma once
#include "qmf.hpp"
#include "prefix.hpp"
namespace ac4 {
struct Curve {
    double low{},high{},boost{},boostAt{},boostMid{},boostKnee{};
    double cut{},cutAt{},cutMid{},cutKnee{};
    double attack=100,release=3000,fastAttack=10,fastRelease=1000;
    double up{},down{};
    bool adaptive{};
    double db(double level) const noexcept;
};
struct ToolTables {
    static constexpr unsigned packSize=3126;
    detail::Prefix drc,absolute[2],difference[2];
    std::array<Curve,6> profiles;
    std::array<double,32> pan;
    std::array<unsigned,8> last;
    explicit ToolTables(Bytes);
};
struct DrcFrame {
    bool active{},reset{};
    std::optional<Curve> curve;
    unsigned config{},frames{};
    int db[4][4][8]{};
    // A presentation gain set can span multiple audio elements in time.
    unsigned durationSlots{},firstSlot{};
};
class DrcReader {
    struct Mode {
        int low{},high{};
        unsigned config{};
        bool defined{},preset{};
        std::optional<Curve> curve;
    };
    std::array<Mode,8> modes{};
    unsigned count{},order[8]{};
    void config(detail::Bits&,const ToolTables&);
public:
    DrcFrame read(detail::Bits&,const ToolTables&,unsigned mode,unsigned slots,bool independent,
                  double target,bool headphones);
};
class DrcSynthesis {
    double previous{},gain=1;
    bool started{};
public:
    void apply(const DrcFrame&,std::span<QmfFrame>,unsigned mode,bool additionalBase,
               unsigned slots,unsigned hz,double linear,std::span<const double> levels);
};
}
