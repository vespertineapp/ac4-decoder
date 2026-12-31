#pragma once
#include "ac4.hpp"
#include <numbers>
#include <array>
namespace ac4 {
struct Loudness {
    std::optional<double> dialnorm,relative,speech,shortTerm,maxShortTerm,truePeak,maxTruePeak;
    std::optional<double> range,momentary,maxMomentary;
    unsigned practice{},version{},boundary{},offset{};
    bool end{};
    double realTime{};
    double gain(double target) const;
    double realTimeGain() const;
};
struct MixCoefficients {
    double center=std::numbers::sqrt2/2,surround=center,correction{};
};
enum class ChannelTarget { five,fiveTwo,fiveFour,seven,sevenTwo,sevenFour,nine,nineTwo,nineFour };
struct Downmix {
    struct Route {unsigned speaker=3; double gain=std::numbers::sqrt2/2;};
    Route front,back;
    double screenLR{},screenC=1,surround=std::numbers::sqrt2/2,height=surround;
};
struct MixInfo {
    unsigned presence=15;
    std::array<Downmix,5> custom{};
    MixCoefficients leftRight,matrix;
    std::optional<double> lfeDb;
    unsigned preferred{};
    std::array<double,9> layoutCorrections{};
    double coreFiveTwo{},coreFive{},coreLR{},coreMatrix{};
};
struct AdvancedDialogueConfig {
    unsigned attackMs{},releaseMs{};
    double ratio{};
};
struct AdvancedDialogue {
    // No numeric defaults are specified in II 6.2.2.5.
    std::optional<AdvancedDialogueConfig> config;
    int offset{};
    unsigned gain{};
    double threshold{};
};
struct Metadata {
    Loudness level;
    MixInfo mix;
    std::optional<std::vector<double>> groupGains;
    double scaleMain=1,scaleCenter=1,scaleFront=1;
    unsigned mainMask{},defaultedPans{};
    std::optional<unsigned> dialogueLimit,panSelector;
    std::optional<unsigned> associatedPan,dialoguePan[2];
    size_t toolStart{},toolBits{},end{};
    std::optional<AdvancedDialogue> advancedDE;
    unsigned payloads{};
    bool emdf{},immersive{},commonTiming{},dialogue{};
};
Metadata audioMetadata(Bytes,unsigned mode,unsigned version,MixInfo prior={},
                       bool associated=false,bool dialogue=false,bool defaultInvalidPan=false);
Metadata presentationMetadata(Bytes,unsigned mode,MixInfo prior={},unsigned groups=1,unsigned presence=15,
                              const Metadata* dependentOn=nullptr);
namespace detail {class Bits;}
// Starts at b_additional_data after any alternative targets.
Metadata objectPresentationMetadata(detail::Bits&,unsigned groups,int coreMode,
                                    MixInfo prior={},const Metadata* dependentOn=nullptr);
unsigned channelWidth(ChannelTarget,bool bass);
std::vector<float> conventionalMix(std::span<const float>,unsigned mode,bool additionalBase,
                                   const MixInfo&,ChannelTarget,bool legacy);
std::vector<float> customMix(std::span<const float>,unsigned mode,const MixInfo&,ChannelTarget);
std::vector<float> stereoMix(std::span<const float>,unsigned mode,bool additionalBase,
                             const MixInfo&,unsigned method);
}
