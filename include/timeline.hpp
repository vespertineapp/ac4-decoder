#pragma once
#include "scene.hpp"
#include "vespertine_ac4.h"
#include "coded_objects.hpp"
#include "movie.hpp"
#include "recovery.hpp"
#include <memory>
#include <variant>
namespace ac4 {
struct ObjectLayer {
    std::vector<ObjectTrack> tracks;
    std::vector<unsigned> columns;
    ObjectUpdates properties;
    unsigned group{};
};
struct ObjectOptions {
    std::optional<double> target;
    bool realTime{};
    double enhancement{},dialogueDb{},associatedDb{};
};
class ObjectProgram {
    friend class Timeline;
    std::vector<float> decodeParsed(Bytes,Frame,bool discard=false);
    DirectDecoder direct;
    void estimateOrigin(unsigned slots) {
        direct.skippedSlots=slots;
        for (auto& item:coded) item.extension.estimateOrigin(slots);
    }
    std::vector<CodedObjectDecoder> coded;
    std::vector<uint8_t> matrices;
    std::vector<Scene> scenes;
    std::vector<ObjectLayer> layers;
    TargetReader targetReader;
    std::optional<TargetPlan> targets;
    std::optional<unsigned> requestId,requestTarget,requestIndex;
    bool complete{},component{},reduced{};
    double ajocBoost{};
    ObjectBalance balance;
    ObjectOptions options;
    Fade fade=Fade::linearGain;
    std::deque<std::vector<double>> audioGains;
    void elementGains(Bytes,const Frame&,const Group&);
    struct ChannelControls {
        ObjectBalance balance;
        std::optional<unsigned> pan;
        std::vector<Metadata> audio;
    };
    std::deque<ChannelControls> channelControls;
    std::vector<ObjectTrack> channelTracks(const Audio&,unsigned) const;
    std::vector<float> channelGroup(Bytes,const Frame&,const Metadata&,bool);
    std::vector<ObjectProgram> children;
    std::optional<Metadata> info;
    std::deque<std::vector<double>> gains;
    unsigned position(const Frame&) const;
    const Presentation& renderPresentation(const Frame&) const;
    std::vector<float> mixPresentation(Bytes,Frame,bool discard);
    void convert(const Frame&,std::vector<float>&,bool discard);
    double correction=1;
    std::vector<ObjectChoice> choose(Bytes,const Frame&);
    std::optional<RateConverter> converter;
    std::optional<Frame> previous;
    unsigned group,width,objects{},bankDelay{};
    uint64_t updates{};

public:
    ObjectProgram(Bytes,Bytes,Bytes,Bytes,Bytes,Bytes,Bytes,unsigned groupIndex,unsigned speakers);
    std::vector<float> decode(Bytes);
    // Full presentations only. The caller supplies the synchronized set.
    std::vector<float> decodeJoined(std::span<const Bytes> frames);
    void configure(ObjectOptions opt);
    void useLinearPower() {
        if (previous) throw Error::malformed;
        fade=Fade::linearPower;
    }
    void selectCore() {
        if (previous || reduced) throw Error::malformed;
        coded.front().selectCore();
        reduced=true;
    }
    void enhance(double db) {
        if (previous || !(db>=0 && db<=12)) throw Error::malformed;
        ajocBoost=db;
    }
    void selectTarget(unsigned index) {
        if (previous || requestTarget) throw Error::malformed;
        requestTarget=index;
    }
    void selectId(unsigned id) {
        if (previous || requestId || complete) throw Error::malformed;
        requestId=id;
    }
    // Full program selection includes all object groups and their gains.
    void selectPresentationId(unsigned id) {
        selectId(id);
        complete=true;
    }
    void selectPresentationIndex(unsigned index) {
        if (previous || requestId || complete) throw Error::malformed;
        requestIndex=index;
        complete=true;
    }
    const Metadata& presentationInfo() const {
        if (!info) throw Error::malformed;
        return *info;
    }
    const std::optional<TargetPlan>& targetPlan() const {return targets;}
    unsigned sampleRate() const {return previous?previous->baseHz:0;}
    unsigned channelCount() const {return width?width:objects;}
    unsigned objectCount() const {return objects;}
    // Updated on successful decode. Columns refer to the unrendered PCM.
    std::span<const ObjectLayer> metadata() const {return layers;}
    uint64_t updateCount() const {return updates;}
    unsigned bankLag() const {return bankDelay;}
    unsigned rateLag() const {return converter?converter->delay():0;}
};
struct Window {
    uint64_t skip{},drop{};
    bool recover{},forceRaw{};
    SyncPolicy sync=SyncPolicy::strict;
    bool dsiStereo{},headersOnly{};
    unsigned seekPoints{}; // Bounded, learned during exact replay.
    bool readerMP4{}; // Whole-file reader, with in-library demux and edits.
};
// Owns the samples. Only process() belongs on the render thread.
// Use one consumer and retire the object off that thread.
class PreparedPcm {
    friend class Timeline;
    unsigned channels{};
    size_t next{};
    std::vector<float> pcm;
    unsigned lost{};
public:
    unsigned width() const noexcept {return channels;}
    unsigned concealed() const noexcept {return lost;}
    std::span<const float> data() const noexcept {return pcm;}
    unsigned process(std::span<float> output) noexcept;
};
class Timeline {
public:
    using Decoder=std::variant<Music,ObjectProgram>;
private:
    struct State;
    // Slot changes reuse immutable bytes. State stores non-owning spans.
    const std::vector<uint8_t> media,companion;
    const Window options;
    std::unique_ptr<State> state;
    static PreparedPcm prepareFrom(State&,uint64_t,unsigned);
public:
    // An optional second raw stream must already be synchronized and matched.
    Timeline(std::vector<uint8_t>,Decoder,Window={},std::vector<uint8_t> partner={});
    Timeline(const VAC4Reader&,Decoder,Window);
    ~Timeline();
    uint64_t length() const;
    unsigned sampleRate() const;
    unsigned preroll() const;
    VAC4Progress progress() const noexcept;
    // Stable dry channel mode observed so far. Absent for renders,
    // processed layouts or a mode change across a source splice.
    std::optional<unsigned> channelMode() const;
    // Native routing from the first TOC for headers-only opens.
    uint32_t activeColumns() const;
    // Offline. Keep at most eight additional exact decoder states. Returns
    // the maximum number of preceding units per contiguous range. Zero clears.
    unsigned buildSeekIndex(unsigned points);
    unsigned channelCount() const;
    PreparedPcm prepare(uint64_t start,unsigned count);
    // Start a separate, approximate traversal. No snapshots from this
    // traversal are eligible for exact seeks.
    unsigned startApproximate(uint64_t start,unsigned preroll);
    void endApproximate() noexcept;
    // Worker only. Supply a fresh selection. Returns the first block of
    // the new selection at start, discarding old seek states on success.
    // The caller is responsible for adapting to a new channel count.
    PreparedPcm switchAt(Decoder,uint64_t start,unsigned count);
};
}
