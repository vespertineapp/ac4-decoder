#include "coded_objects.hpp"
#include "payload.hpp"
#include <algorithm>
#include <limits>
#include <cmath>
#include <memory>
namespace ac4 {
using namespace detail;
ObjectUpdates CodedObjectDecoder::updates(Bytes raw,const Frame& f,const Group& g,const Audio& a,
                                          std::span<const ObjectTrack> tracks,Bits& b,unsigned slots) {
    const bool independent=a.ndot!=0;
    ObjectCommon common;
    std::vector<ObjectTime> times;
    if (g.oamd) {
        const auto slice=f.streams[*g.oamd];
        auto part=shared.stream(metadata,raw.subspan(slice.offset,slice.size),tracks,g.oamdIndependent);
        common=std::move(part.common);
        for (auto& block:part.blocks) times.push_back(block.time);
    }
    if (a.commonBit) {
        Bits toc(raw);
        toc.skip(*a.commonBit);
        common=OamdReader::commonData(toc);
    }
    auto down=times;
    ObjectUpdates first;
    first.common=common;
    if (!a.staticDownmix) {
        if (b.flag()) down=OamdReader::timing(b,metadata);
        auto base=selection?std::optional<ObjectChoice>{{true,0}}:std::nullopt;
        first=core.single(metadata,b,objectLayout(g,true),down,independent,common,reduced?selection:base);
        if (b.flag()) {
            auto extra=b.take(8*(1+b.variable(3,frameLimit-1)));
            if (extra.flag()) extra.skip(3);
        }
    }
    require(queue.size()<5);
    queue.push_back(reader.read(b,tables,a.downmix,a.upmix,slots,independent));
    if (b.flag()) times=OamdReader::timing(b,metadata);
    else if (b.flag()) times=down;
    auto base=selection?std::optional<ObjectChoice>{{true,0}}:std::nullopt;
    auto last=full.single(metadata,b,tracks,times,independent,common,reduced?base:selection);
    if (reduced) return first;
    return last;
}
ObjectAudio CodedObjectDecoder::decode(Bytes raw,unsigned group,double db) {
    return decodeParsed(raw,parse(raw,previous?&*previous:nullptr),group,db);
}
ObjectAudio CodedObjectDecoder::decodeParsed(Bytes raw,Frame f,unsigned group,double db,
                                                std::optional<ObjectChoice> choice) {
    require(!previous || bool(selection)==bool(choice),Error::unsupported);
    selection=choice;
    require(group<f.groups.size() && db>=0 && db<=12);
    const auto& g=f.groups[group];
    require(g.present && !g.hsf && g.audio.size()==1,Error::unsupported);
    for (const auto& p:f.presentations) for (auto id:p.groups) if (id==group)
        require(!p.alternative && p.factor==1 && p.fraction==1,Error::unsupported);
    const auto& a=g.audio.front();
    require(a.kind==Kind::ajoc && a.index && a.sampleMultiplier==1,Error::unsupported);
    auto tracks=objectLayout(g,reduced);
    if (previous) {
        require(group==selected && tracks==layout && !f.sourceChange && f.rate==previous->rate &&
                f.baseHz==previous->baseHz,Error::unsupported);
        auto& last=previous->groups[selected].audio.front();
        require(a.downmix==last.downmix && a.staticDownmix==last.staticDownmix &&
                a.core==last.core,Error::unsupported);
    } else {
        require(a.ndot,Error::unsupported);
        selected=group;
        layout=tracks;
    }
    unsigned n=f.internalSamples,slots=n/64;
    auto range=f.streams[*a.index];
    auto part=raw.subspan(range.offset,range.size);
    auto extent=split(part).audio;
    auto bytes=part.subspan(extent.offset,extent.size);
    auto spectra=spectral.core(bytes,a.staticDownmix?(a.lfe?4:3):0,f.sequence,n,1,{},a.ndot!=0,
                               &extension,false,(!a.staticDownmix && a.lfe)?ObjectBass::leading:ObjectBass::none,
                               a.staticDownmix?0:a.downmix);
    auto count=spectra.channels;
    require(count==a.downmix+a.lfe && count<=17 && tracks.size()==(reduced?a.downmix:a.upmix)+a.lfe);
    if (previous) require(codec==spectra.config.codec,Error::unsupported);
    codec=spectra.config.codec;
    size_t at=spectra.consumed;
    if (codec) {
        at=extension.finish(bytes,spectra,n,false);
        for (auto& windows:spectra.windows) if (windows.empty()) windows.push_back(n);
    }
    Bits b(bytes);
    b.skip(at);
    auto properties=updates(raw,f,g,a,objectLayout(g),b,slots);
    if (input.empty()) {
        const auto filter=std::make_unique<AlignedQmf>(n);
        input.assign(count,*filter);
        output.assign(tracks.size(),*filter);
        transforms.reserve(count);
        for (unsigned i=0;i<count;++i) transforms.emplace_back(n,f.baseHz);
    }
    require(input.size()==count && output.size()==tracks.size());
    std::vector<QmfFrame> q(count);
    const auto scratch=std::make_unique<Spectrum>();
    auto& pcm=*scratch;
    for (unsigned c=0;c<count;++c) {
        unsigned start=0;
        for (auto length:spectra.windows[c]) {
            require(length<=n-start && transforms[c].process(
                std::span(spectra.lines[c]).subspan(start,length),std::span(pcm).subspan(start,length)));
            start+=length;
        }
        require(start==n && input[c].analysis(plan,std::span(pcm).first(n),std::span(q[c]).first(slots)));
    }
    auto wait=input[0].controlFrames();
    if (codec) extension.apply(n,f.baseHz,wait,q);
    if (!a.staticDownmix && a.downmix>3) {
        const auto split=a.downmix-(2+a.downmix%2);
        std::rotate(q.begin(),q.begin()+split,q.begin()+a.downmix);
    }
    std::vector<QmfFrame> signal;
    if (queue.size()>wait) {
        auto source=std::span(q).first(a.downmix);
        if (reduced) signal=reconstruct.core(queue.front(),source,slots,db);
        else signal=reconstruct.apply(queue.front(),decorrelation,source,slots,db);
        queue.pop_front();
    } else if (reduced) signal.assign(q.begin(),q.begin()+a.downmix);
    else signal.resize(a.upmix);
    unsigned position=0;
    if (a.lfe) {
        for (auto& t:tracks) if (t.anchor==Anchor::Left || t.anchor==Anchor::Right ||
                                 t.anchor==Anchor::Center) ++position;
        std::rotate(tracks.begin(),tracks.begin()+1,tracks.begin()+position+1);
        for (auto& block:properties.blocks) {
            auto& v=block.objects;
            std::rotate(v.begin(),v.begin()+1,v.begin()+position+1);
        }
    }
    ObjectAudio result{std::move(tracks),{},n,std::move(properties)};
    result.samples.resize(n*output.size());
    for (unsigned c=0;c<output.size();++c) {
        const auto& frame=a.lfe && c==position?q.back():signal[c-(a.lfe && c>position)];
        require(output[c].synthesis(plan,std::span(frame).first(slots),std::span(pcm).first(n),
                                    codec?(slots>16?6:3):0));
        for (unsigned j=0;j<n;++j) {
            require(std::abs(pcm[j])<=std::numeric_limits<float>::max());
            result.samples[j*output.size()+c]=float(pcm[j]);
        }
    }
    previous=std::move(f);
    return result;
}
}
