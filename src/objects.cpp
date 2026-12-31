#include "objects.hpp"
#include "payload.hpp"
#include "bits.hpp"
#include "mix.hpp"
namespace ac4 {
using detail::require;
DirectDecoder::DirectDecoder(Bytes spectral,Bytes qmf,Bytes aspx,Bytes acpl,Bytes oamd) {
    if (!oamd.empty()) tables.emplace(oamd);
    require(spectral.size()==MusicAsf::packSize && qmf.size()==5120 &&
            aspx.size()==13040 && acpl.size()==AcplTables::packSize);
    books.assign(spectral.begin(),spectral.end());
    window.assign(qmf.begin(),qmf.end());
    extension.assign(aspx.begin(),aspx.end());
    coupling.assign(acpl.begin(),acpl.end());
}
ObjectAudio DirectDecoder::decode(Bytes raw,unsigned group) {
    return decodeParsed(raw,parse(raw,previous?&*previous:nullptr),group);
}
ObjectAudio DirectDecoder::decodeParsed(Bytes raw,Frame f,unsigned group,std::span<const ObjectChoice> choices) {
    require(group<f.groups.size());
    auto& g=f.groups[group];
    require(g.present && !g.hsf && g.audio.size()<=32,Error::unsupported);
    for (const auto& p:f.presentations) for (auto id:p.groups) if (id==group)
        require(p.factor==1 && p.fraction==1,Error::unsupported);
    const bool alternate=!choices.empty();
    require(!alternate || (g.oamd && choices.size()==g.audio.size() && tables));
    if (alternate && !previous) individual.resize(choices.size());
    require(individual.size()==choices.size(),Error::unsupported);
    auto tracks=objectLayout(g);
    if (!previous) {
        selected=group;
        layout=tracks;
        elements.reserve(g.audio.size());
        for (size_t j=0;j<g.audio.size();++j)
            elements.emplace_back(books,window,extension,coupling).estimateOrigin(skippedSlots);
    } else require(group==selected && !f.sourceChange && f.rate==previous->rate &&
                   f.baseHz==previous->baseHz && tracks==layout && elements.size()==g.audio.size(),
                   Error::unsupported);
    ObjectAudio out{tracks,{},f.internalSamples,{}};
    if (g.oamd) {
        require(tables.has_value(),Error::unsupported);
        for (const auto& p:f.presentations) for (auto id:p.groups) if (id==group)
            require(!p.alternative,Error::unsupported);
        auto item=f.streams[*g.oamd];
        out.metadata=reader.stream(*tables,raw.subspan(item.offset,item.size),
                                   alternate?std::span<const ObjectTrack>{}:tracks,g.oamdIndependent);
    }
    out.samples.resize(tracks.size()*out.length);
    for (unsigned j=0;j<g.audio.size();++j) {
        const auto& a=g.audio[j];
        require(a.kind==Kind::object && a.index && a.sampleMultiplier==1,Error::unsupported);
        unsigned count=0,bass=0;
        for (auto& track:tracks) if (track.element==j) {++count;bass+=track.low();}
        require(bass<=1 && count>=bass && count<=6);
        const auto n=count-bass;
        require(n==0 || n==1 || n==2 || n==3 || n==5);
        unsigned mode=n==5?3:n?n-1:0;
        auto range=f.streams[*a.index];
        auto bytes=raw.subspan(range.offset,range.size);
        auto extent=split(bytes);
        auto audio=extent.audio;
        if (alternate) {
            detail::Bits b(bytes.subspan(extent.metadata.offset));
            detail::objectMetadataPrefix(b);
            std::vector<ObjectTime> times;
            for (auto& block:out.metadata.blocks) times.push_back(block.time);
            std::vector<ObjectTrack> subset;
            for (const auto& t:tracks) if (t.element==j) subset.push_back(t);
            auto fields=individual[j].single(*tables,b,subset,times,a.ndot!=0,out.metadata.common,choices[j]);
            for (unsigned k=0;k<times.size();++k) {
                auto& row=out.metadata.blocks[k].objects;
                const auto& add=fields.blocks[k].objects;
                row.insert(row.end(),add.begin(),add.end());
            }
            unsigned amount=b.get(7);
            if (b.flag()) amount+=b.variable(3,detail::frameLimit)<<7;
            b.skip(amount);
            b.skip(1);
        }
        auto block=elements[j].process(bytes.subspan(audio.offset,audio.size),mode,f.sequence,
                out.length,f.baseHz,a.ndot!=0,1,{},false,nullptr,
                !n?ObjectBass::alone:bass?ObjectBass::leading:ObjectBass::none);
        require(block.size()==count*out.length);
        for (unsigned k=0;k<tracks.size();++k) if (tracks[k].element==j) {
            const auto s=tracks[k].signal;
            require(s<count);
            unsigned c=bass?(s?s-1:n):s;
            for (unsigned i=0;i<out.length;++i) out.samples[i*tracks.size()+k]=block[i*count+c];
        }
    }
    previous=std::move(f);
    return out;
}
}
