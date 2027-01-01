#include "music.hpp"
#include "mix.hpp"
#include "bits.hpp"
#include "payload.hpp"
#include <algorithm>
#include <cmath>
#include <memory>
namespace ac4 {
using namespace detail;
namespace {
enum class Role { main,dialogue,associated,enhancement };
Role role(const Presentation& p,const Group& g,unsigned i) {
    if (i==1 && (p.config==1 || p.config==4)) return Role::enhancement;
    if (p.config==5) {
        require(g.classifier.has_value());
        if (g.classifier==4) return Role::dialogue;
        if (g.classifier==2 || g.classifier==3 || g.classifier==5) return Role::associated;
    } else if (i) return i==2 || p.config==2 ? Role::associated : Role::dialogue;
    return Role::main;
}
// II tables 57–59 describe the original content in the carrier.
bool carried(Anchor id,unsigned flags) {
    using enum Anchor;
    if (id==BackLeft || id==BackRight) return flags&8;
    if (id==Center) return flags&4;
    if (id==TopFrontLeft || id==TopFrontRight) return flags&1;
    if (id==TopBackLeft || id==TopBackRight) return flags&2;
    return true;
}
// II 6.3.3.1.29–30. Carry a single top pair on the front
// columns in the mixed layout. The two carrier choices denote
// the same side heights and do not add up to a four-height source.
struct Presence {
    unsigned signalled{},render{};
    void add(const Audio& a,Role type) {
        if (a.presence) {
            unsigned flags=*a.presence;
            const auto top=flags&3;
            signalled|=(flags&12)|(top==2?1:top);
            render|=signalled;
        } else {
            // Other elements can contribute sound to a speaker without
            // carrying the flags used in the custom downmix syntax.
            const auto m=*a.channelMode;
            if (m!=1 || type==Role::dialogue) render|=4;
            if (m==5 || m==6) render|=8;
            if (m==9 || m==10) render|=1;
        }
    }
    Route embed(const ChannelOrder& output,const Audio& a,Anchor id) const {
        Route weights{};
        using enum Anchor;
        if (a.presence) {
            const auto flags=*a.presence;
            const auto top=flags&3;
            if (!carried(id,flags)) return weights;
            const bool front=id==TopFrontLeft || id==TopFrontRight;
            const bool back=id==TopBackLeft || id==TopBackRight;
            if ((front || back) && top!=3) {
                const bool left=id==TopFrontLeft || id==TopBackLeft;
                if (output.mode==15) id=left?TopSideLeft:TopSideRight;
                else if ((render&3)==3) {
                    // Equal-power projection, as for the single pair in customMix.
                    weights[output.column(left?TopFrontLeft:TopFrontRight)]=std::sqrt(.5);
                    weights[output.column(left?TopBackLeft:TopBackRight)]=std::sqrt(.5);
                    return weights;
                } else id=left?TopFrontLeft:TopFrontRight;
            }
        }
        weights[output.column(id)]=1;
        return weights;
    }
};
ChannelOrder superset(uint32_t mask,bool three) {
    // II 6.3.3.1.27 explicitly embeds mono plus stereo in stereo.
    if (!three && mask==(ChannelOrder(0).mask|ChannelOrder(1).mask)) return ChannelOrder(1);
    for (unsigned m=0;m<=15;++m) {
        ChannelOrder order(m);
        if ((mask&order.mask)==mask) return order;
    }
    throw Error::unsupported;
}
}
ChannelOrder detail::dryOrder(const Frame& frame,const Presentation& p) {
    uint32_t mask=0;
    bool three=false;
    for (unsigned i=0;i<p.groups.size();++i) {
        if (i==1 && (p.config==1 || p.config==4)) continue;
        for (const auto& a:frame.groups.at(p.groups[i]).audio) {
            require(a.channelMode.has_value(),Error::unsupported);
            mask|=ChannelOrder(*a.channelMode).mask;
            three|=*a.channelMode==2;
        }
    }
    require(mask!=0,Error::unsupported);
    return superset(mask,three);
}
uint32_t detail::activeColumns(const Frame& f,const Presentation& p,const ChannelOrder& output) {
    uint32_t active=0;
    const auto& first=f.groups.at(p.groups.front());
    if (p.groups.size()==1 && first.audio.size()==1) {
        const auto flags=first.audio.front().presence.value_or(15);
        for (unsigned i=0;i<output.size;++i)
            if (carried(output.speakers[i],flags)) active|=1u<<i;
        return active;
    }

    // A mix can move a single height pair or fill a missing speaker
    // from another group. Use the same embedding as the mixer.
    auto each=[&](auto visit) {
        for (unsigned i=0;i<p.groups.size();++i) {
            const auto& g=f.groups.at(p.groups[i]);
            const auto type=role(p,g,i);
            if (type!=Role::enhancement)
                for (const auto& a:g.audio) visit(a,type);
        }
    };
    Presence presence;
    each([&](const Audio& a,Role type) {presence.add(a,type);});
    each([&](const Audio& a,Role type) {
        ChannelOrder source(*a.channelMode);
        if (type==Role::dialogue || (type==Role::associated && source.size==1)) {
            // Angles come from payload metadata. Keep every horizontal destination.
            for (unsigned i=0;i<output.size;++i) {
                using enum Anchor;
                auto id=output.speakers[i];
                if (id==Left || id==Right || id==Center || id==SideLeft || id==SideRight ||
                    id==BackLeft || id==BackRight || id==WideLeft || id==WideRight ||
                    id==ScreenLeft || id==ScreenRight) active|=1u<<i;
            }
            return;
        }
        for (unsigned c=0;c<source.size;++c) {
            auto weights=source.size==1?output.position(0):presence.embed(output,a,source.speakers[c]);
            for (unsigned i=0;i<output.size;++i) if (weights[i]) active|=1u<<i;
        }
    });
    return active;
}
ChannelOrder::ChannelOrder(unsigned m):mode(m) {
    require(mode<=15);
    auto add=[&](Anchor id) {
        require(size<speakers.size());
        speakers[size++]=id;
        mask|=uint32_t(1)<<unsigned(id);
    };
    auto pair=[&](Anchor left,Anchor right){add(left);add(right);};
    using enum Anchor;
    if (mode==15) {
        pair(Lfe,Lfe2);pair(Left,Right);pair(Center,TopCenter);
        pair(SideLeft,SideRight);pair(BackLeft,BackRight);
        pair(TopFrontLeft,TopFrontRight);pair(TopBackLeft,TopBackRight);
        pair(TopSideLeft,TopSideRight);pair(TopFrontCenter,TopBackCenter);
        pair(BottomFrontLeft,BottomFrontRight);pair(BottomFrontCenter,BackCenter);
        pair(WideLeft,WideRight);
        return;
    }
    if (mode>=13) pair(ScreenLeft,ScreenRight);
    else if (mode) pair(Left,Right);
    if (mode!=1) add(Center);
    if (mode>=3) pair(SideLeft,SideRight);
    if (mode==5 || mode==6) pair(BackLeft,BackRight);
    if (mode==7 || mode==8) pair(WideLeft,WideRight);
    if (mode>=9) pair(TopFrontLeft,TopFrontRight);
    if (mode>=11) {
        pair(BackLeft,BackRight);
        pair(TopBackLeft,TopBackRight);
    }
    if (mode>=13) pair(Left,Right);
    if (mode>=4 && !(mode&1)) add(Lfe);
}
unsigned ChannelOrder::column(Anchor id) const {
    for (unsigned i=0;i<size;++i) if (speakers[i]==id) return i;
    throw Error::unsupported;
}
Route ChannelOrder::position(unsigned angle,bool legacy) const {
    const bool wide=mode==7 || mode==8,screen=mode==13 || mode==14;
    const unsigned n=mode<=2?mode+1:(mode<=4 || mode==9 || mode==10)?5:mode>=13?9:7;
    Route weights{};
    auto horizontal=pan(angle,n,legacy,wide);
    using enum Anchor;
    const Anchor map[]={Left,Right,Center,SideLeft,SideRight,wide?WideLeft:BackLeft,
                        wide?WideRight:BackRight,screen?ScreenLeft:WideLeft,screen?ScreenRight:WideRight};
    if (n==1) weights[0]=1;
    else for (unsigned i=0;i<n;++i) if (horizontal[i]) weights[column(map[i])]=horizontal[i];
    return weights;
}
Route detail::pan(unsigned index,unsigned count,bool legacyDialogue,bool widePair) {
    Route weights{};
    double angle=1.5*index;
    if (count==1) {weights[0]=1;return weights;}
    if (count==2) {
        if (angle>30 && angle<=150) angle=30;
        else if (angle>150 && angle<=180) angle=180-angle;
        else if (angle>180 && angle<210) angle=540-angle;
        else if (angle>=210 && angle<330) angle=330;
    }
    if (legacyDialogue && count==2) {
        // I table 216 fixes both gains at one half for a frontal source.
        if (angle>180) angle-=360;
        weights[1]=(angle+30)/60;
        weights[0]=1-weights[1];
        return weights;
    }
    // Increasing azimuth, with the last arc continued past zero.
    unsigned a=0,b=1;
    double left=-30,right=390;
    auto visit=[&](unsigned j,double position) {
        if (position<=angle && position>left) {left=position;a=j;}
        if (position>angle && position<right) {right=position;b=j;}
    };
    if (count==9) {visit(0,315);visit(1,45);visit(7,300);visit(8,60);}
    else {visit(0,330);visit(1,30);}
    if (count>2) {visit(2,0);visit(2,360);}
    if (count==5 || widePair) {visit(3,250);visit(4,110);}
    if (widePair) {visit(5,300);visit(6,60);}
    else if (count>=7) {visit(3,270);visit(4,90);visit(5,225);visit(6,135);}
    double phase=(angle-left)/(right-left)*std::numbers::pi/2;
    weights[a]=std::cos(phase);
    weights[b]=std::sin(phase);
    return weights;
}
std::vector<float> Music::mixProgram(Bytes raw,const Frame& f,const Presentation& p,bool discard) {
    const bool legacy=p.version==0 && !p.metadata && f.version<=1;
    require(grouped && (legacy || (p.version==1 && p.metadata)) && !p.alternative &&
            p.fraction==1,Error::unsupported);
    const bool hybrid=p.config==1 || p.config==4;
    require(hybrid || p.config==0 || p.config==2 || p.config==3 ||
            (!legacy && (!p.config || p.config==5)),Error::unsupported);
    const bool active=playback && (playback->selection.dynamics || playback->selection.enhancement);
    // II 4.8.6. Keep one synthesis history for all frames of a program
    // with dynamics enabled, including changes between curves and gains.
    const bool postMix=!legacy && playback && playback->selection.dynamics;
    if (hybrid) require(p.groups.size()==(p.config==1?2u:3u),Error::unsupported);
    const auto& first=f.groups[p.groups.front()];
    require(!first.audio.empty());
    const auto scale=first.audio.front().sampleMultiplier;
    require(scale==1 || (!legacy && !active && !hybrid && p.factor==1 &&
                         f.baseHz==48000 && (scale==2 || scale==4)),Error::unsupported);
    if (!previous) require(f.independent,Error::unsupported);
    else require(mixedWidth && previous->version==f.version && !f.sourceChange &&
                 f.baseHz==previous->baseHz && f.rate==previous->rate &&
                 presentation().id==p.id && presentation().version==p.version &&
                 presentation().factor==p.factor && presentation().config==p.config &&
                 presentation().groups.size()==p.groups.size(),Error::unsupported);
    std::vector<bool> used(f.streams.size());
    if (p.metadata) used[*p.metadata]=true;
    uint32_t layout=0;
    Presence presence;
    std::optional<unsigned> compactMask;
    bool three=false;
    unsigned total=0;
    std::optional<bool> additional;
    for (unsigned i=0;i<p.groups.size();++i) {
        const auto& g=f.groups[p.groups[i]];
        require(g.present && g.hsf==(scale!=1) && !g.audio.empty() && !g.oamd,Error::unsupported);
        if (hybrid) require(g.audio.size()==1,Error::unsupported);
        if (previous) {
            const auto& before=previous->groups[presentation().groups[i]];
            require(before.audio.size()==g.audio.size() && role(p,before,i)==role(p,g,i),Error::unsupported);
        }
        for (unsigned k=0;k<g.audio.size();++k) {
            const auto& a=g.audio[k];
            require(++total<=16,Error::limit);
            require(a.index && a.channelMode && (a.version==!legacy || f.version==1) &&
                    a.sampleMultiplier==scale && a.hsfIndex.has_value()==g.hsf,Error::unsupported);
            if (previous) {
                const auto& prior=previous->groups[presentation().groups[i]].audio[k];
                require(prior.presence==a.presence && prior.channelMode==a.channelMode,Error::unsupported);
            }
            const unsigned m=*a.channelMode;
            if (reduced) {
                require(!legacy && (m<=4 || (m>=11 && m<=14)),Error::unsupported);
                if (m>=11) {
                    // Only compatible rear and height carriers share an
                    // unrendered core and its final downmix coefficients.
                    unsigned mask=a.presence.value_or(15)&11;
                    if ((mask&3)==2) --mask;
                    require(!compactMask || mask==*compactMask,Error::unsupported);
                    compactMask=mask;
                }
            }
            require(role(p,g,i)!=Role::dialogue || m<=2,Error::unsupported);
            if (hybrid && i==1) require(m<=2,Error::unsupported);
            else {
                if (legacy && i) require(g.audio.size()==1,Error::unsupported);
                presence.add(a,role(p,g,i));
                layout|=ChannelOrder(m).mask;
                three|=m==2;
                if (m>=7 && m<=10) {
                    require(!additional || *additional==a.additionalBase,Error::unsupported);
                    additional=a.additionalBase;
                }
            }
            if (a.hsfIndex) {
                require(*a.hsfIndex<used.size() && !used[*a.hsfIndex]);
                used[*a.hsfIndex]=true;
            }
            for (unsigned j=0;j<p.factor;++j) {
                require(*a.index+j<used.size() && !used[*a.index+j]);
                used[*a.index+j]=true;
            }
        }
    }
    const auto mode=superset(layout,three).mode;
    require(!reduced || (compactMask && mode>=11 && mode<=14),Error::unsupported);
    // Use the 5.X plus one height pair carrier order for the core.
    // Metadata syntax still uses the full presentation mode.
    const ChannelOrder output(reduced?9+unsigned(!(mode%2)):mode);
    require(!legacy || mode==first.audio.front().channelMode,Error::unsupported);
    require(!previous || (mixedWidth==output.size && parts.size()==total),Error::unsupported);
    mixedWidth=output.size;
    mixedMode=output.mode;
    const unsigned rendered=unsigned(p.groups.size())-hybrid;
    if (!previous) {
        parts.assign(total,decoder);
        if (reduced) {
            unsigned k=0;
            for (auto id:p.groups) for (const auto& a:f.groups[id].audio)
                parts[k++].reduced=*a.channelMode>=11;
        }
        if (active) elementTools.assign(total,*playback);
        groupGains.assign(rendered,1.);
        mixHistory.resize(total);
    }
    Metadata md;
    Bytes program;
    if (p.metadata) {
        const auto section=f.streams[*p.metadata];
        program=raw.subspan(section.offset,section.size);
        md=presentationMetadata(program,mode,
                                playback?playback->last.mix:MixInfo{},rendered,presence.signalled,
                                !p.independent && playback?&playback->last:nullptr);
        if (md.groupGains) groupGains=*md.groupGains;
        else md.groupGains=groupGains;
    }
    const auto base=f.internalSamples/p.factor;
    const auto length=base*scale;
    const auto delay=scale==1?std::make_unique<AlignedQmf>(base)->controlFrames():0;
    if (!previous && postMix) programFilters.assign(mixedWidth,*std::make_unique<AlignedQmf>(base));
    std::vector<float> result;
    for (unsigned unit=0;unit<p.factor;++unit) {
        std::vector<std::vector<float>> pcm;
        ProgramMix packet{md,{},{}};
        std::vector<std::vector<QmfFrame>> signals(postMix?total:0);
        std::vector<QmfFrame> waveform;
        if (hybrid) {
            const auto& a=f.groups[p.groups[1]].audio.front();
            auto range=f.streams[*a.index+unit];
            auto bytes=raw.subspan(range.offset,range.size);
            auto extent=split(bytes).audio;
            parts[1].process(bytes.subspan(extent.offset,extent.size),*a.channelMode,f.sequence,
                             base,f.baseHz,(a.ndot>>(p.factor-unit-1))&1,1,{},false,
                             nullptr,ObjectBass::none,{},&waveform);
        }
        for (unsigned i=0;i<p.groups.size();++i) {
            const auto& g=f.groups[p.groups[i]];
            const auto type=role(p,g,i);
            for (const auto& a:g.audio) {
                auto slice=f.streams[*a.index+unit];
                auto part=raw.subspan(slice.offset,slice.size);
                auto layout=split(part);
                auto input=*a.channelMode;
                bool independent=(a.ndot>>(p.factor-unit-1))&1;
                auto& old=mixHistory[pcm.size()];
                auto item=audioMetadata(part.subspan(layout.metadata.offset),input,a.version,
                                        old.mix,type==Role::associated,type==Role::dialogue,
                                        defaultInvalidPan && type==Role::dialogue);
                replacedPans+=item.defaultedPans;
                if (!a.version) {
                    require(item.toolBits>=2);
                    if (!(item.mainMask&1)) item.scaleMain=old.scaleMain;
                    if (!(item.mainMask&2)) item.scaleCenter=old.scaleCenter;
                    if (!(item.mainMask&4)) item.scaleFront=old.scaleFront;
                    if (!item.dialoguePan[0]) {
                        item.dialoguePan[0]=old.dialoguePan[0];
                        item.dialoguePan[1]=old.dialoguePan[1];
                        item.panSelector=old.panSelector;
                    }
                    if (!independent && !item.dialogueLimit) item.dialogueLimit=old.dialogueLimit;
                }
                if (type==Role::dialogue && input==2) {
                    const auto select=item.panSelector.value_or(0);
                    require(select || !item.dialoguePan[0],Error::unsupported);
                    auto& element=parts[pcm.size()];
                    if (!previous && !unit) element.separateDialogue=select!=0;
                    else require(element.separateDialogue==bool(select),Error::unsupported);
                }
                old=item;
                packet.audio.push_back(std::move(item));
                if (type==Role::enhancement) {
                    pcm.emplace_back();
                    continue;
                }
                auto data=part.subspan(layout.audio.offset,layout.audio.size);
                Playback* controls=nullptr;
                if (active) {
                    controls=&elementTools[pcm.size()];
                    const auto& current=packet.audio.back();
                    controls->enqueue(part.subspan(layout.metadata.offset),program,p,a,current,
                                      legacy?current:md,legacy?input:mode,base/64,independent,!legacy,true,unit);
                    auto& drc=controls->queue.back().drc;
                    if (postMix && drc.curve) {
                        if (pcm.empty()) packet.curve=drc;
                        drc={};
                    }
                }
                std::span<const QmfFrame> isolated;
                if (hybrid && !i && controls && controls->selection.enhancement) isolated=waveform;
                Bytes extension;
                if (a.hsfIndex) {
                    auto h=f.streams[*a.hsfIndex];
                    extension=raw.subspan(h.offset,h.size);
                }
                pcm.push_back(parts[pcm.size()].process(data,input,f.sequence,base,f.baseHz,
                    independent,scale,extension,a.additionalBase,controls,ObjectBass::none,isolated,
                    postMix?&signals[pcm.size()]:nullptr));
            }
        }
        if (legacy) {
            auto& controls=packet.controls;
            controls=packet.audio[0];
            if (p.config==0 || p.config==3) controls.level=packet.audio[1].level;
            if (p.config==2 || p.config==3 || p.config==4) {
                const auto& other=packet.audio.back();
                controls.scaleMain=other.scaleMain;
                controls.scaleCenter=other.scaleCenter;
                controls.scaleFront=other.scaleFront;
                controls.associatedPan=other.associatedPan;
            }
        }
        if (playback) playback->last=packet.controls;
        programQueue.push_back(std::move(packet));
        const auto& pending=programQueue.front();
        const auto& info=pending.controls;
        double gain=legacy?1.:1./total;
        if (playback) {
            playback->mix=info.mix;
            if (mode>=11 && mode<=14) playback->mix.presence=presence.render;
            if (!legacy) {
                if (auto level=playback->selection.target) gain*=info.level.gain(*level);
                if (playback->selection.realTime) gain*=info.level.realTimeGain();
            }
        }
        std::vector<double> block(length*mixedWidth);
        std::vector<QmfFrame> sum(postMix?mixedWidth:0);
        unsigned stream=0;
        for (unsigned i=0;i<p.groups.size();++i) {
            const auto& g=f.groups[p.groups[i]];
            const Role type=role(p,g,i);
            if (type==Role::enhancement) {++stream;continue;}
            for (const auto& a:g.audio) {
                auto input=*a.channelMode;
                const bool compact=reduced && input>=11;
                const ChannelOrder source(compact?9+unsigned(!(input%2)):input);
                const auto n=source.size;
                const auto& src=pcm[stream];
                const auto& signal=pending.audio[stream];
                double level=gain;
                if (!legacy) {
                    const unsigned id=i-(hybrid && i>1);
                    require(info.groupGains && id<info.groupGains->size());
                    level*=(*info.groupGains)[id];
                }
                if (playback) {
                    const auto& opt=playback->selection;
                    double db=0;
                    if (type==Role::associated) db=opt.associatedDb;
                    if (type==Role::dialogue)
                        db=std::min(opt.dialogueDb,double(signal.dialogueLimit.value_or(0)));
                    if (legacy && opt.realTime) level*=signal.level.realTimeGain();
                    if (legacy && opt.target) {
                        const bool equal=hybrid || p.config==2 ||
                            pending.audio[0].level.dialnorm==pending.audio[1].level.dialnorm;
                        if (type==Role::associated || equal) {
                            require(signal.level.dialnorm.has_value());
                            db+=*opt.target-*signal.level.dialnorm;
                        }
                    }
                    level*=std::pow(10.,db/20);
                }
                require(postMix?signals[stream].size()==n:src.size()==n*length);
                for (unsigned c=0;c<n;++c) {
                    Route weights{};
                    if (type==Role::dialogue && n==3) {
                        auto select=signal.panSelector.value_or(0);
                        if (select) {
                            if (c+1==select) continue;
                            auto angle=signal.dialoguePan[c-(c>=select)];
                            require(angle.has_value());
                            weights=output.position(*angle,legacy);
                        } else weights[output.column(source.speakers[c])]=1;
                    } else if (type==Role::dialogue) {
                        auto angle=signal.dialoguePan[c].value_or(n==1?0:c?20:220);
                        weights=output.position(angle,legacy);
                    } else if (n==1) {
                        weights=output.position(type==Role::associated?info.associatedPan.value_or(0):0);
                    } else if (compact) {
                        // The side heights are already combined in these
                        // seven signals. Never project their residuals.
                        auto flags=a.presence.value_or(15);
                        if ((c==2 && !(flags&4)) || ((c==5 || c==6) && !(flags&3))) continue;
                        weights[c]=1.;
                    } else {
                        weights=presence.embed(output,a,source.speakers[c]);
                    }
                    for (unsigned k=0;k<mixedWidth;++k) if (weights[k]) {
                        double factor=level*weights[k];
                        if (type!=Role::associated) {
                            factor*=info.scaleMain;
                            auto label=output.speakers[k];
                            if (label==Anchor::Left || label==Anchor::Right) factor*=info.scaleFront;
                            if (label==Anchor::Center) factor*=info.scaleCenter;
                        }
                        if (postMix) {
                            const auto& channel=signals[stream][c];
                            for (unsigned t=0;t<base/64;++t) for (unsigned b=0;b<64;++b)
                                sum[k][t][b]+=factor*channel[t][b];
                        } else for (unsigned j=0;j<length;++j) block[j*mixedWidth+k]+=factor*src[j*n+c];
                    }
                }
                ++stream;
            }
        }
        if (postMix) {
            const unsigned slots=base/64;
            if (programQueue.size()>delay && pending.curve.active) {
                // Use the permitted final mix as the side-chain input too.
                auto levels=playback->sideChain(sum,slots,mode,pending.curve,info);
                playback->compressor.apply(pending.curve,sum,mode,false,slots,f.baseHz,
                                           1.,std::span(levels).first(slots));
            }
            const auto scratch=std::make_unique<Spectrum>();
            auto& column=*scratch;
            for (unsigned c=0;c<mixedWidth;++c) {
                require(programFilters[c].synthesis(*decoder.plan,std::span(sum[c]).first(slots),
                                                     std::span(column).first(base),6));
                for (unsigned j=0;j<base;++j) block[j*mixedWidth+c]=column[j];
            }
        }
        if (programQueue.size()>delay) programQueue.pop_front();
        for (double x:block) {
            require(std::isfinite(float(x)));
            result.push_back(float(x));
        }
    }
    if (external && f.rate!=13) {
        if (!converter) converter.emplace(f.rate,mixedWidth);
        std::vector<float> out(result.size()*2);
        auto count=converter->process(result,f.phase,out,discard);
        require(count && (scale!=1 || count==f.samples));
        out.resize(count*mixedWidth);
        result.swap(out);
    }
    if (playback && reduced) return playback->renderCore(std::move(result),mode);
    if (playback) return playback->render(std::move(result),mode,additional.value_or(false),legacy);
    return result;
}
}
