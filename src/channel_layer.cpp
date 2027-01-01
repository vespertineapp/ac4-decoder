#include "timeline.hpp"
#include "payload.hpp"
#include "mix.hpp"
#include <algorithm>
#include <cmath>
#include <memory>

namespace ac4 {
using namespace detail;
std::vector<ObjectTrack> ObjectProgram::channelTracks(const Audio& a,unsigned element) const {
    require(a.kind==Kind::channel && a.channelMode && *a.channelMode<=15 && a.version==1 &&
            a.sampleMultiplier==1,Error::unsupported);
    const auto mode=*a.channelMode;
    const bool core=reduced && mode>=11 && mode<=14;
    const ChannelOrder order(core?mode%2?9:10:mode);
    std::vector<ObjectTrack> tracks;
    for (unsigned c=0;c<order.size;++c) {
        auto id=order.speakers[c];
        if (core && id==Anchor::TopFrontLeft) id=Anchor::TopSideLeft;
        if (core && id==Anchor::TopFrontRight) id=Anchor::TopSideRight;
        // II table 23 calls the outer front pair Lw, Rw. Table A.27
        // places those carriers in the L, R columns for embedding.
        if (order.mode==13 || order.mode==14) {
            if (id==Anchor::Left) id=Anchor::WideLeft;
            if (id==Anchor::Right) id=Anchor::WideRight;
        }
        tracks.push_back({id,element,c,c,{},false});
    }
    return tracks;
}

namespace {
// A channel substream in an object presentation uses its own channel mode.
// The object renderer has a dedicated LFE slot, and wide instead of screen
// speakers in its largest configuration.
std::vector<float> routeBed(std::vector<float> pcm,const Audio& a,const Metadata& md,
                            unsigned width,std::optional<unsigned> associated,bool reduced) {
    const unsigned mode=*a.channelMode;
    require(mode<15 && (width==6 || width==12 || width==16),Error::unsupported);
    const bool low=mode>=4 && !(mode%2);
    const bool core=reduced && mode>=11;
    const unsigned count=mode<=2?mode+1:mode<=4?5+low:mode<=10 || core?7+low:mode;
    require(pcm.size()%count==0 && pcm.size()/count<=2048);
    const auto length=pcm.size()/count;
    std::vector<float> out(length*width);
    if ((md.dialogue && mode<=1) || (!mode && associated)) {
        const unsigned horizontal=width==6?5:width==12?7:9;
        for (unsigned c=0;c<count;++c) {
            const auto angle=md.dialogue?md.dialoguePan[c].value_or(mode?(c?20:220):0):*associated;
            auto weights=pan(angle,horizontal);
            for (unsigned k=0;k<horizontal;++k) if (weights[k])
                for (unsigned j=0;j<length;++j)
                    out[j*width+k+(k>=3)]+=float(pcm[j*count+c]*weights[k]);
        }
        return out;
    }
    require(!md.dialogue || !md.panSelector,Error::unsupported);
    if (core) {
        MixInfo info;
        info.presence=a.presence.value_or(15);
        const auto bed=coreSpeakers(pcm,mode,info,width>6,1.);
        const unsigned stride=(width>6?7:5)+low;
        for (unsigned j=0;j<length;++j) {
            auto x=bed.data()+j*stride;
            auto y=out.data()+j*width;
            if (low) y[3]=x[stride-1];
            for (unsigned c=0;c<5;++c) y[c+(c>=3)]=x[c];
            if (width>6) for (unsigned c=0;c<2;++c) {
                y[(width==12?8:10)+c]=float(x[5+c]*std::sqrt(.5));
                y[(width==12?10:14)+c]=float(x[5+c]*std::sqrt(.5));
            }
        }
        return out;
    }
    if (width==16 && (mode==7 || mode==8)) {
        for (unsigned j=0;j<length;++j) {
            for (unsigned k=0;k<7;++k) out[j*width+k+(k<3?0:k<5?1:3)]=pcm[j*count+k];
            if (low) out[j*width+3]=pcm[j*count+7];
        }
        return out;
    }
    auto target=width==6?ChannelTarget::five:ChannelTarget::sevenFour;
    std::vector<float> mix;
    if (mode>=11) {
        MixInfo info;
        info.presence=a.presence.value_or(15);
        for (unsigned j=0;j<pcm.size();j+=count)
            for (unsigned c=0;c<2;++c) std::swap(pcm[j+5+c],pcm[j+7+c]);
        mix=customMix(pcm,mode,info,target);
    } else mix=conventionalMix(pcm,mode,a.additionalBase,{},target,false);
    auto n=channelWidth(target,low);
    require(mix.size()==n*length);
    for (unsigned j=0;j<length;++j) {
        if (low) out[j*width+3]=mix[j*n+n-1];
        for (unsigned c=0;c<n-low;++c) {
            unsigned k=c+(c>=3);
            if (width==16 && c>=7) k+=c>=9?4:2;
            require(k<width);
            out[j*width+k]=mix[j*n+c];
        }
    }
    return out;
}
}
std::vector<float> ObjectProgram::channelGroup(Bytes raw,const Frame& f,const Metadata& program,
                                                bool associated) {
    const auto& g=f.groups[group];
    require(component && !g.audio.empty() && !g.oamd && !g.hsf && g.audio.size()<=32);
    const auto length=f.internalSamples;
    const auto delay=std::make_unique<AlignedQmf>(length)->controlFrames();
    if (!previous) {
        for (const auto& a:g.audio) {
            direct.elements.emplace_back(direct.books,direct.window,direct.extension,direct.coupling);
            objects+=unsigned(channelTracks(a,0).size());
            if (reduced && *a.channelMode>=11 && *a.channelMode<=14)
                direct.elements.back().selectCore();
        }
        require(objects && objects<=128,Error::limit);
    }
    require(direct.elements.size()==g.audio.size() && channelControls.size()<=4);
    auto& next=channelControls.emplace_back();
    next.balance=balance;
    if (associated) next.pan=program.associatedPan.value_or(0);
    layers.clear();
    std::vector<float> result(length*channelCount());
    unsigned col=0;
    for (unsigned i=0;i<g.audio.size();++i) {
        const auto& a=g.audio[i];
        const auto range=f.streams[*a.index];
        const auto bytes=raw.subspan(range.offset,range.size);
        const auto layout=split(bytes);
        next.audio.push_back(audioMetadata(bytes.subspan(layout.metadata.offset),*a.channelMode,a.version));
        auto signal=direct.elements[i].process(bytes.subspan(layout.audio.offset,layout.audio.size),
            *a.channelMode,f.sequence,length,f.baseHz,a.ndot,1,{},a.additionalBase);
        auto& layer=layers.emplace_back();
        layer.group=group;
        layer.tracks=channelTracks(a,i);
        const auto n=unsigned(layer.tracks.size());
        require(col+n<=objects && signal.size()==n*length);
        const auto& pending=channelControls.front();
        const auto& md=pending.audio[i];
        double adjustment=md.dialogue?
            std::pow(10.,std::min(options.dialogueDb,double(md.dialogueLimit.value_or(0)))/20.):1.;
        for (unsigned c=0;c<n;++c) {
            layer.columns.push_back(col+c);
            const auto id=layer.tracks[c].anchor;
            double factor=adjustment;
            if (width) {
                factor*=pending.balance.main;
                if (id==Anchor::Center) factor*=pending.balance.center;
                if (id==Anchor::Left || id==Anchor::Right) factor*=pending.balance.front;
            }
            for (unsigned j=0;j<length;++j) {
                auto& x=signal[j*n+c];
                x=float(x*factor);
                require(std::isfinite(x));
                if (!width) result[j*objects+col+c]=x;
            }
        }
        if (width) {
            auto speaker=routeBed(std::move(signal),a,md,width,pending.pan,reduced);
            for (unsigned j=0;j<speaker.size();++j) {
                result[j]+=speaker[j];
                require(std::isfinite(result[j]));
            }
        }
        col+=n;
    }
    require(col==objects);
    if (channelControls.size()>delay) channelControls.pop_front();
    previous=f;
    return result;
}
}
