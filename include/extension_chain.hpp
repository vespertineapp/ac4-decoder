#pragma once
#include "extend.hpp"
#include "joint.hpp"
#include <deque>
namespace ac4 {
struct CoreDialogue;
class ExtensionChain : public SpectralExtensionReader {
    struct Control {
        ExtensionConfig cfg;
        CompandControl comp;
        std::vector<AspxFrame> data;
        std::vector<AcplControl> coupling;
        bool additionalBase;
        std::optional<JointControl> joint;
    };
    JointChannelReader jointReader;
    JointChannelDecoder jointDecoder;
    AspxTables tables;
    std::optional<AcplTables> acpl;
    std::vector<AcplState> reader;
    std::vector<AcplSynthesis> processor;
    void couple(Control&,unsigned slots,std::span<QmfFrame>);
    std::vector<AspxState> states;
    std::vector<AspxSynthesis> synthesis;
    std::deque<Control> queue;
    std::vector<TrackPair> pairs;
    unsigned codec{},skippedSlots{};
public:
    void estimateOrigin(unsigned slots) {skippedSlots=slots;}
    explicit ExtensionChain(Bytes data) : tables(data) {}
    ExtensionChain(Bytes data,Bytes cpl) : tables(data),acpl(std::in_place,cpl) {}
    size_t readExtension(Bytes,const Spectra&,unsigned,bool) override;
    size_t finish(Bytes audio,const Spectra& spectra,unsigned base,bool additionalBase);
    void apply(unsigned length,unsigned hz,unsigned wait,std::span<QmfFrame> frames,bool reduced=false,
               CoreDialogue* front=nullptr);
};
}
