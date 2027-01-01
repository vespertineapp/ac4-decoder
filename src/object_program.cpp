#include "timeline.hpp"
#include <algorithm>
#include <cmath>
#include <memory>
namespace ac4 {
using detail::require;
ObjectProgram::ObjectProgram(Bytes b,Bytes q,Bytes a,Bytes c,Bytes j,Bytes m,Bytes i,
                             unsigned groupIndex,unsigned speakers):
    direct(b,q,a,c,m),group(groupIndex),width(speakers) {
    coded.emplace_back(b,q,a,c,j,m);
    require(!width || width==6 || width==12 || width==16);
    require(i.size()==IsfPlan::packSize);
    matrices.assign(i.begin(),i.end());
}
std::vector<float> ObjectProgram::decode(Bytes raw) {
    return decodeParsed(raw,parse(raw,previous?&*previous:nullptr));
}
std::vector<ObjectChoice> ObjectProgram::choose(Bytes raw,const Frame& f) {
    bool present=!requestId;
    const Presentation* selected=nullptr;
    for (const auto& p:f.presentations) {
        if (requestId && p.id!=requestId) continue;
        present=true;
        if (!p.enabled) continue;
        if (std::find(p.groups.begin(),p.groups.end(),group)==p.groups.end()) continue;
        require(!selected || (!requestId && !p.alternative && !selected->alternative),Error::unsupported);
        selected=&p;
    }
    require(present,Error::range);
    require(selected,Error::unsupported);
    require(!previous || selected->alternative==targets.has_value(),Error::unsupported);
    if (!selected->alternative) {
        require(!requestTarget,Error::unsupported);
        return {};
    }
    require(selected->metadata && !selected->multiPID,Error::unsupported);
    const auto slice=f.streams[*selected->metadata];
    const auto& list=selected->groups;
    unsigned start=0,count=0;
    bool found=false;
    for (auto id:list) {
        if (id==group) {
            require(!found);
            start=count;
            found=true;
        }
        count+=unsigned(f.groups[id].audio.size());
        require(count<=512,Error::limit);
    }
    detail::Bits b(raw.subspan(slice.offset,slice.size));
    targets=targetReader.read(b,count);
    // Unrendered output defaults to the ordinary property sets.
    const auto n=f.groups[group].audio.size();
    if (!width && !requestTarget) return std::vector<ObjectChoice>(n,{true,0});
    const auto device=width==6?Device::surround:Device::height;
    const auto index=requestTarget?*requestTarget:targets->select(device);
    require(index<targets->targets.size(),Error::unsupported);
    const auto& t=targets->targets[index];
    if (width) correction=t.correction?std::exp2(*t.correction/6):targets->gain(device);
    return {t.streams.begin()+start,t.streams.begin()+start+n};
}
std::vector<float> ObjectProgram::decodeParsed(Bytes raw,Frame f,bool discard) {
    if (complete) return mixPresentation(raw,std::move(f),discard);
    require(group<f.groups.size() && !f.groups[group].audio.empty(),Error::unsupported);
    const auto& g=f.groups[group];
    require(g.present && !g.hsf && g.audio.size()<=32,Error::unsupported);
    const unsigned total=unsigned(objectLayout(g,reduced).size());
    const auto choices=choose(raw,f);
    std::vector<bool> used(f.streams.size());
    if (g.oamd) used[*g.oamd]=true;
    for (const auto& p:f.presentations) for (auto id:p.groups) if (id==group) {
        require(p.factor==1 && p.fraction==1,Error::unsupported);
        if (p.metadata) {
            require(p.metadata!=g.oamd);
            used[*p.metadata]=true;
        }
    }
    std::vector<unsigned> plain,matricesAt;
    unsigned inputs=0;
    if (previous) require(g.audio.size()==previous->groups[group].audio.size(),Error::unsupported);
    for (unsigned i=0;i<g.audio.size();++i) {
        const auto& a=g.audio[i];
        require(a.index && !used[*a.index] && a.sampleMultiplier==1);
        used[*a.index]=true;
        if (previous) require(a.kind==previous->groups[group].audio[i].kind,Error::unsupported);
        (a.kind==Kind::ajoc?matricesAt:plain).push_back(i);
        inputs+=a.kind==Kind::ajoc?a.downmix+a.lfe:a.objects;
    }
    require(inputs<=128,Error::limit);
    elementGains(raw,f,g);
    const auto count=matricesAt.size()+!plain.empty();
    if (!previous) {
        bankDelay=std::make_unique<AlignedQmf>(f.internalSamples)->signalDelay()+961;
        if (matricesAt.size()>1) coded.resize(matricesAt.size(),coded.front());
        // Metadata offsets address the returned codec frame. Keep
        // the integer control queue separate from filter impulse lag.
        const auto control=std::make_unique<AlignedQmf>(f.internalSamples)->controlFrames()*f.internalSamples;
        if (width) for (size_t i=0;i<count;++i)
            scenes.emplace_back(width,matrices,control,std::nullopt,Screen{},fade);
        objects=total;
    }
    require(total==objects && (!width || scenes.size()==count),Error::unsupported);

    // II 6.3.9.4–5. Direct signals share a single metadata sequence.
    // Each coded substream carries its own updates and may use different times.
    auto subset=[&](std::span<const unsigned> elements) {
        Frame part;
        part.version=f.version;
        part.rate=f.rate;
        part.baseHz=f.baseHz;
        part.sequence=f.sequence;
        part.internalSamples=f.internalSamples;
        part.sourceChange=f.sourceChange;
        part.independent=f.independent;
        part.streams=f.streams;
        auto& local=part.groups.emplace_back();
        local.present=true;
        local.oamd=g.oamd;
        local.oamdIndependent=g.oamdIndependent;
        for (auto i:elements) local.audio.push_back(g.audio[i]);
        return part;
    };
    std::vector<ObjectAudio> parts;
    if (!plain.empty()) {
        std::vector<ObjectChoice> directChoices;
        if (!choices.empty()) for (auto index:plain) directChoices.push_back(choices[index]);
        auto& item=parts.emplace_back(direct.decodeParsed(raw,subset(plain),0,directChoices));
        for (auto& t:item.tracks) t.element=plain[t.element];
    }
    for (unsigned i=0;i<matricesAt.size();++i) {
        auto indices=std::span(matricesAt).subspan(i,1);
        std::optional<ObjectChoice> choice;
        if (!choices.empty()) choice=choices[indices.front()];
        auto& item=parts.emplace_back(coded[i].decodeParsed(raw,subset(indices),0,ajocBoost,choice));
        for (auto& t:item.tracks) t.element=matricesAt[i];
    }
    layers.clear();
    layers.resize(parts.size());
    unsigned column=0;
    for (unsigned e=0;e<g.audio.size();++e) for (unsigned j=0;j<parts.size();++j)
        for (auto& t:parts[j].tracks) if (t.element==e) layers[j].columns.push_back(column++);
    require(column==total);
    std::vector<float> block(f.internalSamples*channelCount());
    for (unsigned j=0;j<parts.size();++j) {
        auto& item=parts[j];
        auto& layer=layers[j];
        layer.group=group;
        require(item.length==f.internalSamples && layer.columns.size()==item.tracks.size() &&
                item.samples.size()==item.length*item.tracks.size());
        if (!audioGains.empty()) {
            const auto& row=audioGains.front();
            require(row.size()==g.audio.size());
            for (unsigned k=0;k<item.tracks.size();++k) {
                auto idx=item.tracks[k].element;
                require(idx<row.size());
                for (unsigned l=k;l<item.samples.size();l+=unsigned(item.tracks.size())) {
                    item.samples[l]=float(item.samples[l]*row[idx]);
                    require(std::isfinite(item.samples[l]));
                }
            }
        }
        updates+=item.metadata.blocks.size();
        if (width) {
            auto mix=scenes[j].render(item,balance);
            require(mix.size()==block.size());
            for (unsigned i=0;i<block.size();++i) {
                block[i]+=mix[i];
                require(std::isfinite(block[i]));
            }
        } else {
            const auto n=item.tracks.size();
            for (unsigned i=0;i<item.length;++i) for (unsigned c=0;c<n;++c)
                block[i*objects+layer.columns[c]]=item.samples[i*n+c];
        }
        layer.tracks=std::move(item.tracks);
        layer.properties=std::move(item.metadata);
    }
    if (!audioGains.empty() && audioGains.size()>std::make_unique<AlignedQmf>(f.internalSamples)->controlFrames())
        audioGains.pop_front();
    if (correction!=1.) for (auto& value:block) {
        value=float(value*correction);
        require(std::isfinite(value));
    }
    if (!component) convert(f,block,discard);
    previous=std::move(f);
    return block;
}
void ObjectProgram::convert(const Frame& f,std::vector<float>& block,bool discard) {
    if (f.rate!=13) {
        if (!converter) converter.emplace(f.rate,channelCount());
        std::vector<float> converted(f.samples*channelCount());
        require(converter->process(block,f.phase,converted,discard)==f.samples);
        block.swap(converted);
    }
}
}
