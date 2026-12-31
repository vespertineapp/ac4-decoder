#pragma once
#include "bits.hpp"
#include "metadata.hpp"
#include "targets.hpp"
#include <array>
#include <limits>
namespace ac4 {
struct OamdTables {
    static constexpr unsigned packSize=704;
    std::array<unsigned,16> duration;
    std::array<double,16> distance;
    std::array<double,4> shortDiv;
    std::array<double,64> divergence;
    explicit OamdTables(Bytes);
};
struct ObjectProperties {
    double gainDb=-std::numeric_limits<double>::infinity(),priority{};
    double x=.5,y=.5,z{};
    std::array<double,3> width{};
    double screen{},depth=1,distance=1,divergence{};
    unsigned zone{};
    bool active{},snap{},elevation{},noTrim{},noTracking{};
    std::optional<unsigned> headphone;
    unsigned category{};
    bool noDucking{};
};
struct ObjectTime {
    unsigned sample{},ramp{};
};
struct ObjectBlock {
    ObjectTime time;
    std::vector<ObjectProperties> objects;
};
struct ObjectTrim {
    unsigned mode{};
    double center{},surround{},height{},heightBalance{},listenerBalance{};
};
struct BedMix {
    double wide=std::numbers::sqrt2/2,combine=wide,fold=wide;
    MixInfo stereo;
    // Five or seven base channels, each in middle, back, front pair order.
    std::array<std::array<Downmix::Route,3>,2> routes{};
};
struct ObjectCommon {
    double screen=1;
    bool distribute{};
    std::vector<uint8_t> extra;
    bool warp{},noTracking{};
    std::optional<unsigned> headphone;
    std::array<ObjectTrim,9> trim{};
    BedMix bed;
};
struct ObjectUpdates {
    ObjectCommon common;
    std::vector<ObjectBlock> blocks;
    size_t endBit{};
};
class OamdReader {
    struct State {
        ObjectProperties properties;
        int coord[3]={31,31,0};
    };
    struct Override {
        std::optional<double> gain;
        std::optional<std::array<double,3>> position;
    };
    std::vector<std::vector<Override>> alternatives;
    void applyAlternatives(detail::Bits&,std::span<const ObjectTrack>,ObjectUpdates&,ObjectChoice);
    std::vector<State> state;
    ObjectCommon common;
    void info(detail::Bits&,const OamdTables&,State&,bool fresh,bool dynamic,const ObjectProperties* preceding);
public:
    static ObjectCommon commonData(detail::Bits&);
    static std::vector<ObjectTime> timing(detail::Bits&,const OamdTables&);
    ObjectUpdates single(const OamdTables&,detail::Bits&,std::span<const ObjectTrack>,
                         std::span<const ObjectTime>,bool independent,const ObjectCommon&,
                         std::optional<ObjectChoice> choice={});
    ObjectUpdates stream(const OamdTables&,Bytes,std::span<const ObjectTrack>,bool independent);
};
}
