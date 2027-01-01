#pragma once
#include "asf.hpp"
#include "resample.hpp"
#include "playback.hpp"
#include "qmf.hpp"
#include "extension_chain.hpp"
#include "synthesis.hpp"
namespace ac4 {
struct Dsi;
// Off-thread test entries. Untrimmed PCM in decoder units. Processing is opt-in.
// Discard the working decoder on a parse or synthesis failure.
class ElementDecoder {
    MusicAsf spectral;
    std::vector<Synthesis> channels;
    std::optional<QmfPlan> plan;
    std::vector<AlignedQmf> filters;
    std::optional<ExtensionChain> extensionChain;
    bool reduced{},separateDialogue{};
    friend class Music;
    unsigned previousCodec{},previousMode{}, previousLength{}, previousHz{};
public:
    explicit ElementDecoder(Bytes tables) : spectral(tables) {}
    ElementDecoder(Bytes tables,Bytes window) : spectral(tables),plan(std::in_place,window) {}
    ElementDecoder(Bytes tables,Bytes window,Bytes aspx) : spectral(tables),plan(std::in_place,window),
        extensionChain(std::in_place,aspx) {}
    ElementDecoder(Bytes tables,Bytes window,Bytes aspx,Bytes acpl) : spectral(tables),
        plan(std::in_place,window),extensionChain(std::in_place,aspx,acpl) {}
    std::vector<float> process(Bytes audio,unsigned mode,unsigned sequence,unsigned base,
                               unsigned hz,bool independent,unsigned scale=1,Bytes extension={},bool additionalBase=false,
                               Playback* playback=nullptr,ObjectBass bass=ObjectBass::none,
                               std::span<const QmfFrame> isolated={},std::vector<QmfFrame>* capture=nullptr);
    void estimateOrigin(unsigned slots) {
        if (extensionChain) extensionChain->estimateOrigin(slots);
    }
    void selectCore() {
        if (!channels.empty() || reduced) throw Error::malformed;
        reduced=true;
    }
    unsigned channelCount() const {
        return reduced && !channels.empty()?7+unsigned(!(previousMode%2)):unsigned(channels.size());
    }
};
class Music {
    friend class Timeline;
    std::vector<float> decodeParsed(Bytes,Frame,bool discard=false);
    ElementDecoder decoder;
    struct ProgramMix {
        Metadata controls;
        std::vector<Metadata> audio;
        DrcFrame curve;
    };
    std::vector<ElementDecoder> parts;
    std::deque<ProgramMix> programQueue;
    std::vector<AlignedQmf> programFilters;
    std::vector<double> groupGains;
    std::vector<Metadata> mixHistory;
    std::vector<Playback> elementTools;
    unsigned mixedWidth{},mixedMode{};
    std::vector<float> mixProgram(Bytes,const Frame&,const Presentation&,bool discard);
    std::optional<Playback> playback;
    std::optional<Frame> previous;
    bool grouped{},external{},defaultInvalidPan{},reduced{};
    uint64_t replacedPans{};
    std::optional<unsigned> requestedIndex,requestedId;
    struct StereoDescription {
        unsigned hz,rate;
        bool preVirtualized;
    };
    std::optional<StereoDescription> stereoDescription;
    unsigned selected{},group{};
    unsigned resolve(const Frame&) const;
    std::optional<RateConverter> converter;
public:
    explicit Music(Bytes tables) : decoder(tables) {}
    Music(Bytes tables,Bytes window) : decoder(tables,window) {}
    Music(Bytes tables,Bytes window,Bytes aspx) : decoder(tables,window,aspx),grouped(true) {}
    Music(Bytes tables,Bytes window,Bytes aspx,Bytes acpl) : decoder(tables,window,aspx,acpl),grouped(true) {}
    // Explicitly use a matching version 1 stereo description for a version 2 presentation.
    void selectDsiStereo(const Dsi&);
    // Immersive 5.X.2 core, before speaker downmix.
    void selectCore() {
        if (previous || playback || reduced) throw Error::malformed;
        decoder.selectCore();
        reduced=true;
    }
    // For damaged dialogue substreams in a channel mix only.
    void recoverDialoguePan() {
        if (previous) throw Error::malformed;
        defaultInvalidPan=true;
    }
    uint64_t defaultedPans() const {return replacedPans;}
    void selectIndex(unsigned index) {
        if (previous || requestedId) throw Error::malformed;
        requestedIndex=index;
    }
    void selectId(unsigned id) {
        if (previous || requestedIndex || stereoDescription) throw Error::malformed;
        requestedId=id;
    }
    const Presentation& presentation() const {
        if (!previous) throw Error::malformed;
        return previous->presentations[selected];
    }
    void configure(Bytes tables,PlaybackOptions options) {
        if (previous) throw Error::malformed;
        playback.emplace(tables,options,reduced);
    }
    bool preservesLayout() const {
        return !playback || (!playback->selection.stereo && !playback->selection.channels);
    }
    bool foldsToStereo() const {return playback && playback->selection.stereo.has_value();}
    const Metadata& metadata() const {
        if (!playback || !previous) throw Error::malformed;
        return playback->current();
    }
    void externalClock() { if (previous) throw Error::malformed; external=true; }
    std::vector<float> decode(Bytes raw);
    // II 5.1.2. Supply one synchronized raw frame per explicitly matched stream.
    std::vector<float> decodeJoined(std::span<const Bytes> frames);
    unsigned channelCount() const {
        const auto n=mixedWidth?mixedWidth:decoder.channelCount();
        return previous && playback?playback->width(n):n;
    }
    unsigned sampleRate() const { return previous ? previous->baseHz*previous->groups[group].audio[0].sampleMultiplier : 0; }
};
}
