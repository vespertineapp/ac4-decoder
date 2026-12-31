#pragma once
#include "metadata.hpp"
#include "dialogue.hpp"
#include <deque>
namespace ac4 {
struct PlaybackOptions {
    std::optional<double> target;
    std::optional<unsigned> stereo;
    bool realTime{},dynamics{},headphones{};
    double enhancement{};
    // Required only for active, nonflat, level-dependent compression.
    std::optional<double> fullScale;
    std::optional<ChannelTarget> channels;
    // Relative user adjustments. Positive dialogue gain is limited by the stream.
    double dialogueDb{},associatedDb{};
};
class Playback {
    friend class Music;
    struct Packet {
        Metadata info;
        DialogueFrame dialogue;
        DrcFrame drc;
        double gain=1.;
    };
    ToolTables books;
    DrcReader dynamics,embeddedDynamics;
    DialogueReader dialogue;
    DrcSynthesis compressor;
    DrcFrame programGains;
    unsigned nextUnit{},period{};
    DialogueSynthesis enhance;
    std::deque<Packet> queue;
    Metadata last;
    MixInfo mix;
    PlaybackOptions selection;
    bool reduced{};
    std::array<double,32> sideChain(std::span<const QmfFrame>,unsigned slots,
                                    unsigned mode,const DrcFrame&,const Metadata&) const;
    void enqueue(Bytes audio,Bytes program,const Presentation&,const Audio&,
                 const Metadata& stream,const Metadata& controls,unsigned drcMode,
                 unsigned slots,bool independent,bool modern,bool mixed,unsigned unit);
public:
    Playback(Bytes,PlaybackOptions,bool reduced=false);
    bool needsFront() const {return reduced && selection.enhancement>0;}
    // For a multiplied version 1 presentation submit each consecutive
    // element with its zero-based ordinal and the same presentation bytes.
    void submit(Bytes audio,Bytes program,const Presentation&,const Group&,unsigned slots,
                bool independent,bool modern,unsigned unit=0);
    void apply(std::span<QmfFrame>,unsigned slots,unsigned delay,unsigned hz,unsigned mode,bool base,
               std::span<const QmfFrame> isolated={},const CoreDialogue* front=nullptr);
    const Metadata& current() const {return last;}
    std::vector<float> renderCore(std::vector<float>,unsigned mode) const;
    std::vector<float> render(std::vector<float>,unsigned mode,bool base,bool legacy=false) const;
    unsigned width(unsigned input) const {
        if (selection.stereo) return 2;
        return selection.channels?channelWidth(*selection.channels,input>=6 && !(input&1)):input;
    }
};
}
