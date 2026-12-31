#pragma once
#include "objects.hpp"
#include <deque>
namespace ac4 {
class IsfPlan {
    std::vector<double> data;
public:
    static constexpr unsigned packSize=81*83*8;
    explicit IsfPlan(Bytes);
    // Layout zero selects stereo. Layouts 1 through 9 follow ChannelTarget.
    std::span<const double> weights(unsigned system,unsigned ordinal,unsigned layout) const;
};
// Part II table A.27 supplies speaker identities. Packing belongs to
// this PCM interface. Unsupported widths have no declared order.
std::span<const Anchor> renderOrder(unsigned width) noexcept;
struct ObjectBalance {
    double main=1,center=1,front=1;
    bool operator==(const ObjectBalance&) const = default;
};
struct Screen {
    double x=.5,z=0,width=1,height=1;
};
enum class Fade { linearGain,linearPower };
class Scene {
    Fade fade;
    Screen screen;
    using Gains=std::array<double,16>;
    struct Key {
        uint64_t sample;
        unsigned ramp;
        std::vector<Gains> gains;
    };
    unsigned n,delay;
    std::optional<unsigned> trim;
    std::optional<IsfPlan> isf;
    uint64_t clock{};
    std::vector<ObjectTrack> layout;
    std::vector<ObjectProperties> lastPosition;
    ObjectBalance balance;
    std::deque<Key> pending;
    std::vector<Gains> current,from,goal;
    unsigned phase{},duration{};
    Gains route(unsigned,const ObjectProperties&,const ObjectCommon&) const;
public:
    explicit Scene(unsigned channels,Bytes matrices={},unsigned metadataDelay=0,
                   std::optional<unsigned> trimIndex={},Screen target={},Fade law=Fade::linearGain);
    std::vector<float> render(const ObjectAudio&,ObjectBalance={});
};
}
