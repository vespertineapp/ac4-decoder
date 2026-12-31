#include "emdf.hpp"
#include "timeline.hpp"
#include "payload.hpp"
#include "mix.hpp"
#include <cmath>
#include <algorithm>
namespace ac4 {
using detail::require;
void ObjectProgram::configure(ObjectOptions opt) {
    require(!previous && opt.enhancement>=0 && opt.enhancement<=12 &&
            opt.dialogueDb<=12 && opt.associatedDb<=0 &&
            (!opt.target || (*opt.target>=-64 && *opt.target<=0)));
    options=opt;
    ajocBoost=opt.enhancement;
}
void ObjectProgram::elementGains(Bytes raw,const Frame& f,const Group& g) {
    if (!options.dialogueDb && !options.enhancement) return;
    auto& packet=audioGains.emplace_back();
    for (auto& a:g.audio) {
        require(a.version==1 && a.index,Error::unsupported);
        auto part=f.streams[*a.index];
        auto bytes=raw.subspan(part.offset,part.size);
        detail::Bits prefix(bytes.subspan(split(bytes).metadata.offset));
        auto md=detail::objectMetadataPrefix(prefix);
        double db=0;
        if (md.dialogue) {
            const double cap=md.dialogueLimit.value_or(0);
            db=std::min(options.dialogueDb,cap);
            if (a.kind==Kind::object) db+=std::min(options.enhancement,cap);
        }
        packet.push_back(std::pow(10.,db/20));
    }
    require(audioGains.size()<=5);
}
unsigned ObjectProgram::position(const Frame& f) const {
    if (requestIndex) {
        require(*requestIndex<f.presentations.size() && f.presentations[*requestIndex].enabled,
                Error::unsupported);
        return *requestIndex;
    }
    std::optional<unsigned> found;
    for (unsigned i=0;i<f.presentations.size();++i) {
        auto& p=f.presentations[i];
        if (requestId && p.enabled && p.id==requestId) {
            require(!found,Error::unsupported);
            found=i;
        }
    }
    require(found.has_value(),Error::unsupported);
    return *found;
}

const Presentation& ObjectProgram::renderPresentation(const Frame& f) const {
    const auto& p=f.presentations[position(f)];
    require(p.version==1 && p.metadata && p.factor==1 && !p.multiPID &&
            !p.groups.empty() && p.groups.size()<=16 && (!p.config || p.config==0 ||
            p.config==2 || p.config==3 || p.config==5),Error::unsupported);
    bool objects=false;
    for (unsigned id:p.groups) {
        const auto& g=f.groups[id];
        require(g.present && !g.hsf && !g.audio.empty(),Error::unsupported);
        if (g.audio.front().kind==Kind::channel)
            require(!g.oamd && !p.alternative && !requestTarget,Error::unsupported);
        else objects=true;
    }
    require(objects,Error::unsupported);
    return p;
}

std::vector<float> ObjectProgram::mixPresentation(Bytes raw,Frame f) {
    const auto& p=renderPresentation(f);
    // The timeline assembles fractional transmissions before decoding.
    require(p.fraction==1,Error::unsupported);
    if (previous) {
        const auto& before=previous->presentations[position(*previous)];
        require(before.id==p.id && before.groups==p.groups && before.config==p.config &&
                before.alternative==p.alternative && f.rate==previous->rate && !f.sourceChange,
                Error::unsupported);
    } else require(f.independent,Error::unsupported);
    std::vector<bool> used(f.streams.size());
    auto claim=[&](unsigned index) {
        require(index<used.size() && !used[index]);
        used[index]=true;
    };
    detail::validateAuxiliary(raw,f,p);
    claim(*p.metadata);
    for (unsigned id:p.emdf) claim(id);
    bool staticOnly=true,bass=false,hasHeightCore=false;
    unsigned streams=0,count=0,inputs=0;
    for (unsigned id:p.groups) {
        const auto& g=f.groups[id];
        const bool channels=g.audio.front().kind==Kind::channel;
        if (g.oamd) claim(*g.oamd);
        for (const auto& a:g.audio) {
            require(++streams<=32,Error::limit);
            require(a.index && (a.kind==Kind::channel)==channels,Error::unsupported);
            claim(*a.index);
            if (channels) {
                const auto n=unsigned(channelTracks(a,0).size());
                count+=n;
                // The full carrier width also bounds work for reduced output.
                const bool height=*a.channelMode>=11 && *a.channelMode<=14;
                inputs+=height?*a.channelMode:n;
                if (height) {
                    hasHeightCore=true;
                    bass|=!(n%2);
                }
                continue;
            }
            staticOnly&=a.kind==Kind::ajoc && a.staticDownmix;
            bass|=a.lfe;
            inputs+=a.kind==Kind::object?a.objects:a.downmix+a.lfe;
        }
        if (!channels) count+=unsigned(objectLayout(g,reduced).size());
        require(count<=128 && inputs<=128,Error::limit);
    }
    const auto section=f.streams[*p.metadata];
    detail::Bits b(raw.subspan(section.offset,section.size));
    if (p.alternative) targets=targetReader.read(b,streams);
    const auto core=staticOnly?(hasHeightCore?5:3)+int(bass):-1;
    auto md=objectPresentationMetadata(b,unsigned(p.groups.size()),core,info?info->mix:MixInfo{},
                                       !p.independent && info?&*info:nullptr);
    if (!md.groupGains) {
        if (info) md.groupGains=info->groupGains;
        else md.groupGains.emplace(p.groups.size(),1.);
    }
    require(md.groupGains && md.groupGains->size()==p.groups.size());

    if (!previous) {
        ObjectProgram prototype=*this;
        prototype.complete=false;
        prototype.component=true;
        prototype.requestId.reset();
        prototype.requestIndex.reset();
        children.assign(p.groups.size(),prototype);
        for (unsigned i=0;i<children.size();++i) children[i].group=p.groups[i];
        objects=count;
        bankDelay=AlignedQmf(f.internalSamples).signalDelay()+961;
    }
    require(objects==count && children.size()==p.groups.size());
    auto isAssociated=[&](unsigned i) {
        const auto& g=f.groups[p.groups[i]];
        return p.config==5?(g.classifier==2 || g.classifier==3 || g.classifier==5):
               (p.config==2 && i==1) || (p.config==3 && i==2);
    };
    if (width) {
        const auto& level=md.mix.layoutCorrections;
        const auto db=reduced && staticOnly?(width==6?md.mix.coreFive:0.):
            width==6?level[0]:width==12?level[5]:0.;
        auto& packet=gains.emplace_back(*md.groupGains);
        double factor=std::exp2(db/6)/streams;
        if (options.target) factor*=md.level.gain(*options.target);
        if (options.realTime) factor*=md.level.realTimeGain();
        for (unsigned i=0;i<packet.size();++i) {
            const bool associated=isAssociated(i);
            if (associated) packet[i]*=std::pow(10.,options.associatedDb/20);
            children[i].balance=associated?ObjectBalance{}:
                ObjectBalance{md.scaleMain,md.scaleCenter,md.scaleFront};
            packet[i]*=factor;
        }
    }
    info=std::move(md);
    std::vector<float> result(f.internalSamples*channelCount());
    layers.clear();
    unsigned column=0;
    Frame selected=f;
    selected.presentations={p};
    for (unsigned i=0;i<children.size();++i) {
        auto& child=children[i];
        const bool channels=f.groups[p.groups[i]].audio[0].kind==Kind::channel;
        if (child.previous)
            require(channels==!child.channelControls.empty(),
                    Error::unsupported);
        auto pcm=channels?child.channelGroup(raw,selected,*info,isAssociated(i)):child.decodeParsed(raw,selected);
        auto n=child.channelCount();
        require(pcm.size()==n*f.internalSamples && column+child.objectCount()<=objects);
        if (width) {
            require(n==width);
            const double scale=gains.front()[i];
            for (unsigned k=0;k<result.size();++k) {
                result[k]=float(result[k]+scale*pcm[k]);
                require(std::isfinite(result[k]));
            }
        } else {
            for (unsigned j=0;j<f.internalSamples;++j)
                std::copy_n(pcm.begin()+j*n,n,result.begin()+j*objects+column);
        }
        for (auto& layer:child.layers) {
            for (auto& c:layer.columns) c+=column;
            updates+=layer.properties.blocks.size();
            layers.push_back(std::move(layer));
        }
        column+=child.objectCount();
    }
    if (width && gains.size()>AlignedQmf(f.internalSamples).controlFrames()) gains.pop_front();
    convert(f,result);
    previous=std::move(f);
    return result;
}
}
