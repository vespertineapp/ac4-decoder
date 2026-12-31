#pragma once
#include "objects.hpp"
#include "ajoc.hpp"
namespace ac4 {
class CodedObjectDecoder {
    friend class ObjectProgram;
    ObjectAudio decodeParsed(Bytes,Frame,unsigned,double,std::optional<ObjectChoice> choice={});
    std::optional<ObjectChoice> selection;
    MusicAsf spectral;
    ExtensionChain extension;
    QmfPlan plan;
    AjocTables tables;
    AcplTables decorrelation;
    OamdTables metadata;
    OamdReader shared,core,full;
    AjocReader reader;
    AjocSynthesis reconstruct;
    std::optional<Frame> previous;
    std::vector<ObjectTrack> layout;
    std::vector<Synthesis> transforms;
    std::vector<AlignedQmf> input,output;
    std::deque<AjocPacket> queue;
    unsigned selected{},codec{};
    bool reduced{};
    ObjectUpdates updates(Bytes,const Frame&,const Group&,const Audio&,std::span<const ObjectTrack>,detail::Bits&,
                          unsigned slots);
public:
    CodedObjectDecoder(Bytes books,Bytes qmf,Bytes aspx,Bytes acpl,Bytes ajoc,Bytes oamd):
        spectral(books),extension(aspx,acpl),plan(qmf),tables(ajoc),decorrelation(acpl),metadata(oamd) {}
    void selectCore() {
        if (previous || reduced) throw Error::malformed;
        reduced=true;
    }
    ObjectAudio decode(Bytes raw,unsigned group,double dialogueDb=0);
};
}
