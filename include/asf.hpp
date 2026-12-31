#pragma once
#include "speech.hpp"
#include <array>

namespace ac4 {
using Spectrum = std::array<double,8192>;
struct ExtensionConfig {
    unsigned mode{},codec{},start{},stop{},noiseGroups{},resolution{};
    bool quantize{},scale{},interpolate{},preflat{},limit{},moreEnvelopes{};
    unsigned paramBands{},couplingStart{};
    bool quant0{},quant1{};
    unsigned variable{};
};
struct CompandControl {
    unsigned count{};
    bool sync{},average{};
    std::array<bool,5> enabled{};
};
enum class ObjectBass { none, leading, alone };
struct Spectra {
    size_t consumed{};
    ExtensionConfig config;
    CompandControl compand;
    unsigned channels{};
    std::vector<std::vector<unsigned>> windows;
    std::vector<Spectrum> lines{};
};
using BandEdges = std::array<std::array<std::vector<unsigned>,5>,3>;
class SpectralExtensionReader {
public:
    virtual size_t readExtension(Bytes,const Spectra&,unsigned,bool)=0;
    virtual ~SpectralExtensionReader()=default;
};

class MusicAsf {
    BandEdges offsets;
    uint8_t side[3][5][32][5]{};
    std::optional<ExtensionConfig> previous;
    detail::SpeechTables speech;
    std::vector<detail::SpeechState> states;
    struct Node {
        int child[2]{-1,-1};
        int symbol{-1};
    };
    std::array<std::vector<Node>,13> trees;
    std::array<float,256> noise{};
public:
    static constexpr unsigned packSize=37032;
    explicit MusicAsf(Bytes numericData);
    // Ends before the A-SPX payload. Zero-filled missing tracks still
    // require reconstruction and must never be played as a complete element.
    Spectra core(Bytes audio,unsigned mode,unsigned sequence,unsigned base,
                 unsigned scale=1,Bytes extension={},bool independent=true,
                 SpectralExtensionReader* reader=nullptr,bool additionalBase=false,
                 ObjectBass bass=ObjectBass::none,unsigned variable=0,bool separateDialogue=false);
    Spectra element(Bytes audio, unsigned mode, unsigned sequence, unsigned base,
                    unsigned scale=1, Bytes extension={}, bool independent=true);
    Spectra decode(Bytes audio, unsigned channels, unsigned sequence, unsigned base=2048,
                   unsigned scale=1, Bytes extension={}, bool independent=true);
};
}
