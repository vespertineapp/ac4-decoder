#include "emdf.hpp"
#include "music.hpp"
#include "movie.hpp"
#include "bits.hpp"
#include "payload.hpp"
#include <cmath>
#include <limits>

namespace ac4 {
using namespace detail;
namespace {
// Part II 5.3.3.1. Keep paired outputs in the same slots as their inputs.
void couple(double* x,bool wide,bool extended) {
    auto pair=[&](unsigned a,unsigned b,double gain) {
        const double mid=x[a],side=x[b];
        x[a]=(mid+side)*gain;
        x[b]=(mid-side)*gain;
    };
    x[2]*=extended?1:2;
    for (unsigned i=3;i<7;++i) pair(i,i+4,extended?1.:std::sqrt(2.));
    for (unsigned i=0;i<2;++i) {
        if (wide) {
            pair(i,i+11,1.);
            std::swap(x[i],x[i+11]);
        } else x[i]*=extended?1:2;
    }
}
}

std::vector<float> ElementDecoder::process(Bytes audio,unsigned mode,unsigned sequence,unsigned base,
                                           unsigned hz,bool independent,unsigned scale,Bytes extension,bool additionalBase,
                                           Playback* playback,ObjectBass bass,
                                           std::span<const QmfFrame> isolated,std::vector<QmfFrame>* capture) {
    require(!reduced || (mode>=11 && mode<=14 && scale==1),Error::unsupported);
    require(!capture || (plan && scale==1));
    require(isolated.empty() || (playback && isolated.size()<=3));
    require((hz==44100 && base==2048 && scale==1) || hz==48000);
    require(scale==1 || scale==2 || scale==4);
    require(!playback || plan,Error::unsupported);
    require(scale==1 || !playback,Error::unsupported);
    if (channels.empty()) require(independent,Error::unsupported);
    else require(mode==previousMode && base*scale==previousLength && hz*scale==previousHz,
                 Error::unsupported);
    require(extensionChain || bass==ObjectBass::none);
    auto spectra=extensionChain ? spectral.core(audio,mode,sequence,base,scale,extension,independent,
                                                &*extensionChain,additionalBase,bass,0,separateDialogue)
                                : spectral.element(audio,mode,sequence,base,scale,extension,independent);
    const auto count=spectra.channels,length=base*scale;
    const auto codec=spectra.config.codec;
    if (!channels.empty()) require(previousCodec==codec,Error::unsupported);
    if (codec) {
        require(extensionChain.has_value(),Error::unsupported);
        extensionChain->finish(audio,spectra,base,additionalBase);
        for (auto& row:spectra.windows) if (row.empty()) row.push_back(base);
    }
    if (channels.empty()) {
        previousCodec=codec;
        channels.reserve(count);
        for (unsigned i=0;i<count;++i) channels.emplace_back(length,hz*scale);
        if (plan && scale==1) filters.assign(count,AlignedQmf(length));
        previousMode=mode;
        previousLength=length;
        previousHz=hz*scale;
    }
    require(channels.size()==count);
    std::vector<double> time(count*length);
    Spectrum pcm;
    for (unsigned c=0;c<count;++c) {
        unsigned start=0;
        for (auto n:spectra.windows[c]) {
            require(n<=length-start);
            require(channels[c].process(std::span(spectra.lines[c]).subspan(start,n),
                                        std::span(pcm).subspan(start,n)));
            start+=n;
        }
        require(start==length);
        for (unsigned i=0;i<length;++i) time[i*count+c]=pcm[i];
    }
    if (reduced && !codec) {
        for (unsigned j=0;j<length;++j) for (unsigned c=0;c<7;++c) time[j*count+c]*=2;
    } else if (!reduced && codec<=1 && mode>=11 && mode<=14)
        for (unsigned j=0;j<length;++j) couple(time.data()+j*count,mode>=13,codec==1);
    if (codec || playback || capture) {
        std::vector<QmfFrame> q(count);
        const auto slots=length/64;
        for (unsigned c=0;c<count;++c) {
            for (unsigned j=0;j<length;++j) pcm[j]=time[j*count+c];
            require(filters[c].analysis(*plan,std::span(pcm).first(length),std::span(q[c]).first(slots)));
        }
        CoreDialogue front;
        auto extra=playback && playback->needsFront()?&front:nullptr;
        if (codec) extensionChain->apply(length,hz,filters[0].controlFrames(),q,reduced,extra);
        unsigned delay=codec?(slots>16?6:3):0;
        if (capture || !isolated.empty()) {
            for (unsigned c=0;c<count;++c)
                require(filters[c].align(std::span(q[c]).first(slots),delay));
            delay=6;
        }
        if (playback) playback->apply(q,slots,filters[0].controlFrames(),hz,mode,additionalBase,isolated,extra);
        if (capture) {
            if (reduced) {
                require(q.size()==mode);
                if (!(mode%2)) q[7]=q.back();
                q.resize(channelCount());
            }
            *capture=std::move(q);
            return {};
        }
        for (unsigned c=0;c<count;++c) {
            require(filters[c].synthesis(*plan,std::span(q[c]).first(slots),
                                         std::span(pcm).first(length),delay));
            for (unsigned j=0;j<length;++j) time[j*count+c]=pcm[j];
        }
    } else if (plan && scale==1) {
        for (unsigned c=0;c<count;++c) {
            for (unsigned j=0;j<length;++j) pcm[j]=time[j*count+c];
            auto samples=std::span(pcm).first(length);
            require(filters[c].process(*plan,samples,samples));
            for (unsigned j=0;j<length;++j) time[j*count+c]=pcm[j];
        }
    }
    if (reduced) {
        const auto width=channelCount();
        require(count==mode && width<=count);
        for (unsigned j=0;j<length;++j) {
            for (unsigned c=0;c<7;++c) time[j*width+c]=time[j*count+c];
            if (width==8) time[j*width+7]=time[j*count+count-1];
        }
        time.resize(width*length);
    }
    std::vector<float> result(time.size());
    for (size_t i=0;i<time.size();++i) {
        require(std::abs(time[i])<=std::numeric_limits<float>::max());
        result[i]=float(time[i]);
    }
    return result;
}

void Music::selectDsiStereo(const Dsi& dsi) {
    require(!previous && !requestedId && !requestedIndex);
    require(dsi.version==1 && dsi.bitstreamVersion==2 && dsi.presentations.size()==2,
            Error::unsupported);
    const auto& a=dsi.presentations[0];
    const auto& b=dsi.presentations[1];
    const auto& d=a.version==1?a:b;
    require((a.version==2 || b.version==2) && d.version==1 && d.understood && d.enabled && d.id &&
            d.config==31 && d.compatibility==0 && d.channelMode==1 && d.channels==1,Error::unsupported);
    requestedId=d.id;
    stereoDescription=StereoDescription{dsi.baseHz,dsi.rate,d.preVirtualized};
}
unsigned Music::resolve(const Frame& f) const {
    // A version 2 presentation can carry a compatible stereo signal.
    // The version 1 description in dac4 must identify it explicitly.
    if (!stereoDescription && f.version==2 && f.presentations.size()==1 &&
        f.presentations.front().version==2 && f.groups.size()==1 &&
        f.groups.front().audio.size()==1 && f.groups.front().audio.front().kind==Kind::channel &&
        (!requestedIndex || !*requestedIndex) &&
        (!requestedId || requestedId==f.presentations.front().id))
        throw Error::stereoDescription;
    if (requestedIndex) {
        require(*requestedIndex<f.presentations.size(),Error::unsupported);
        return *requestedIndex;
    }
    if (!requestedId) {
        require(f.presentations.size()==1,Error::unsupported);
        return 0;
    }
    std::optional<unsigned> found;
    for (unsigned i=0;i<f.presentations.size();++i) {
        const auto& p=f.presentations[i];
        if (p.id==requestedId && p.enabled) {
            require(!found,Error::unsupported);
            found=i;
        }
    }
    require(found.has_value(),Error::unsupported);
    return *found;
}
std::vector<float> Music::decode(Bytes raw) {
    return decodeParsed(raw,parse(raw,previous?&*previous:nullptr));
}
std::vector<float> Music::decodeParsed(Bytes raw,Frame f) {
    const auto index=resolve(f);
    const auto& p=f.presentations[index];
    const bool modern=f.version==2 || (f.version==1 && p.version==1);
    require(modern || (p.version==0 && !p.metadata),Error::unsupported);
    require((!modern || grouped) && p.enabled && !p.multiPID && !p.groups.empty(),Error::unsupported);
    if (stereoDescription) {
        require(f.version==2 && p.version==2 && !p.compatibility && !p.config &&
                p.preVirtualized==stereoDescription->preVirtualized && f.baseHz==stereoDescription->hz &&
                f.rate==stereoDescription->rate && f.presentations.size()==1 && p.groups.size()==1 &&
                f.groups.size()==1 && f.groups.front().audio.size()==1,Error::unsupported);
        auto& a=f.groups.front().audio.front();
        require(a.kind==Kind::channel && a.channelMode && !a.presence &&
                !a.additionalBase && a.sampleMultiplier==1,Error::unsupported);
        // Table 56 describes version 1 only. Select the channel mode explicitly
        // declared for this ID by table E.11. Keep the original presentation version.
        a.channelMode=1;
    }
    validateAuxiliary(raw,f,p);
    if (p.groups.size()>1 || f.groups[p.groups.front()].audio.size()>1) {
        auto result=mixProgram(raw,f,p);
        selected=index;
        group=p.groups.front();
        previous=std::move(f);
        return result;
    }
    require(!mixedWidth,Error::unsupported);
    const auto gid=p.groups[0];
    const auto& g=f.groups[gid];
    require((modern ? (p.version==1 || stereoDescription) && p.metadata && !p.alternative && p.fraction==1 &&
             !p.config : p.version==0) && (!g.hsf || p.factor==1) &&
            (!p.config || p.config==5) &&
            g.audio.size()==1 && (modern || g.hsf==bool(p.config)),Error::unsupported);
    const auto& a=g.audio.front();
    require(a.index && a.channelMode && (modern || *a.channelMode!=2) && *a.channelMode<=(modern?15u:10u) &&
            (a.sampleMultiplier>1)==g.hsf && (requestedId || requestedIndex ||
            (f.groups.size()==1 && f.streams.size()==p.factor+g.hsf+modern+p.emdf.size())),Error::unsupported);
    if (modern) require(*p.metadata<*a.index || *p.metadata>=*a.index+p.factor);
    else require(f.independent==bool(a.ndot>>(p.factor-1)));
    if (!previous) require(f.independent,Error::unsupported);
    else require(f.version==previous->version && !f.sourceChange && f.baseHz==previous->baseHz && f.rate==previous->rate &&
                 presentation().id==p.id && presentation().version==p.version &&
                 presentation().factor==p.factor,
                 Error::unsupported);
    const auto scale=a.sampleMultiplier;
    if (previous) require(previous->groups[group].audio[0].sampleMultiplier==scale);
    Bytes extension;
    if (g.hsf) {
        require(a.hsfIndex && a.hsfIndex!=a.index && a.hsfIndex!=p.metadata);
        const auto h=f.streams[*a.hsfIndex];
        extension=raw.subspan(h.offset,h.size);
    }
    const auto base=f.internalSamples/p.factor;
    std::vector<float> result;
    for (unsigned unit=0;unit<p.factor;++unit) {
        const auto range=f.streams[*a.index+unit];
        const auto part=raw.subspan(range.offset,range.size);
        const auto layout=split(part);
        if (!a.version && !playback) {
            const bool associated=g.classifier==2 || g.classifier==3 || g.classifier==5;
            auto md=audioMetadata(part.subspan(layout.metadata.offset),*a.channelMode,0,{},
                                  associated,g.classifier==4);
            require(md.toolBits>=2);
        }
        const bool independent=(a.ndot>>(p.factor-unit-1))&1;
        if (playback) {
            require(scale==1 || (!playback->selection.dynamics && !playback->selection.enhancement),
                    Error::unsupported);
            Bytes program;
            if (modern) {
                const auto m=f.streams[*p.metadata];
                program=raw.subspan(m.offset,m.size);
            }
            playback->submit(part.subspan(layout.metadata.offset),program,p,g,base/64,independent,modern,unit);
        }
        auto block=decoder.process(part.subspan(layout.audio.offset,layout.audio.size),
                                   *a.channelMode,f.sequence,base,f.baseHz,independent,scale,extension,a.additionalBase,
                                   playback && scale==1?&*playback:nullptr);
        // Part I 5.4 excludes QMF tools at high sampling rates.
        if (playback && scale!=1) {
            require(playback->queue.size()==1);
            auto& packet=playback->queue.front();
            playback->mix=packet.info.mix;
            for (auto& v:block) {
                v=float(v*packet.gain);
                require(std::isfinite(v));
            }
            playback->queue.pop_front();
        }
        if (!unit) result.reserve(p.factor*block.size());
        result.insert(result.end(),block.begin(),block.end());
    }
    if (external && f.rate!=13) {
        const unsigned sourceCount=decoder.channelCount();
        if (!converter) converter.emplace(f.rate,sourceCount);
        std::vector<float> converted((result.size()/sourceCount*2)*sourceCount);
        const auto count=converter->process(result,f.phase,converted);
        require(count && (scale!=1 || count==f.samples));
        converted.resize(count*sourceCount);
        result.swap(converted);
    }
    if (playback) result=reduced?playback->renderCore(std::move(result),*a.channelMode):
        playback->render(std::move(result),*a.channelMode,a.additionalBase,!modern);
    selected=index;
    group=gid;
    previous=std::move(f);
    return result;
}
}
