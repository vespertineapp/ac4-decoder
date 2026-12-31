#pragma once
#include "music.hpp"
#include "oamd.hpp"
namespace ac4 {
struct ObjectAudio {
    std::vector<ObjectTrack> tracks;
    std::vector<float> samples;
    unsigned length{};
    ObjectUpdates metadata;
};
class DirectDecoder {
    friend class ObjectProgram;
    ObjectAudio decodeParsed(Bytes,Frame,unsigned,std::span<const ObjectChoice> choices={});
    std::vector<uint8_t> books,window,extension,coupling;
    std::vector<ObjectTrack> layout;
    std::vector<ElementDecoder> elements;
    std::optional<Frame> previous;
    unsigned selected{},skippedSlots{};
    std::optional<OamdTables> tables;
    OamdReader reader;
    std::vector<OamdReader> individual;
public:
    DirectDecoder(Bytes spectral,Bytes qmf,Bytes aspx,Bytes acpl,Bytes oamd={});
    ObjectAudio decode(Bytes raw,unsigned group);
};
}
