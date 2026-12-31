#include "emdf.hpp"
#include "metadata.hpp"
#include "mix.hpp"
#include <cmath>
namespace ac4 {
using namespace detail;
double Loudness::realTimeGain() const {
    return std::pow(10.,realTime/20);
}
double Loudness::gain(double target) const {
    require(dialnorm && target>=-64 && target<=0);
    return std::exp2((target-*dialnorm)/6);
}
namespace {
bool lfe(unsigned mode) {return (mode>=4 && !(mode&1)) || mode==15;}
void loudness(Bits& b,Loudness& l,bool modern,bool programme) {
    if (programme) {
        l.version=b.get(2);
        if (l.version==3) l.version+=b.get(4);
        l.practice=b.get(4);
        if (l.practice) {
            if (b.flag()) b.skip(3);
            b.skip(1);
        }
    } else b.skip(1);
    auto read=[&](std::optional<double>& value) {
        if (b.flag()) value=(int(b.get(11))-1024)/10.;
    };
    read(l.relative);
    read(l.speech);
    if (l.speech) b.skip(3);
    read(l.shortTerm); read(l.maxShortTerm);
    read(l.truePeak); read(l.maxTruePeak);
    if (programme && b.flag()) {
        l.boundary=1;
        do {
            require(l.boundary<512);
            l.boundary*=2;
        } while (!b.flag());
        l.end=b.flag();
        if (b.flag()) l.offset=b.get(11);
    }
    if (b.flag()) {l.range=b.get(10)/10.;b.skip(3);}
    read(l.momentary);read(l.maxMomentary);
    if (modern && b.flag()) l.realTime=(int(b.get(8))-128)/4.;
    if (b.flag()) {
        auto extension=b.take(b.extended(5,4));
        if (!modern && extension.remaining() && extension.flag())
            l.realTime=(int(extension.get(8))-128)/4.;
    }
}
double correction(Bits& b) {
    unsigned code=b.get(5);
    return code==31?0:(15.-code)/2;
}
}
void detail::coefficients(Bits& b,MixInfo& m,bool bass,bool legacy) {
    auto read=[&](MixCoefficients& x) {
        auto linear=[](unsigned n) {return n==7?0.:std::exp2((2.-n)/4);};
        x.center=linear(b.get(3));
        unsigned index=b.get(3);
        require(index>=2);
        x.surround=linear(index);
    };
    read(m.leftRight);
    if (legacy && b.flag()) m.leftRight.correction=correction(b);
    if (b.flag()) read(m.matrix);
    if (legacy && b.flag()) m.matrix.correction=correction(b);
    if (bass && b.flag()) m.lfeDb=5.5-b.get(5);
    m.preferred=b.get(2);
}
namespace {
void optional(Bits& b,unsigned width) {if (b.flag()) b.skip(width);}
unsigned pan(Bits& b) {
    unsigned angle=b.get(8);
    require(angle<240);
    return angle;
}
void associatedMix(Bits& b,Metadata& md,std::optional<bool> mono={}) {
    unsigned flag=1;
    for (double* value:{&md.scaleMain,&md.scaleCenter,&md.scaleFront}) {
        if (b.flag()) {
            md.mainMask|=flag;
            unsigned code=b.get(8);
            *value=code==255?0:std::pow(10.,-.015*code);
        }
        flag*=2;
    }
    if (mono?*mono:b.flag()) md.associatedPan=pan(b);
}
void tools(Bits& b,Metadata& md,unsigned width) {
    unsigned n=b.get(width);
    if (b.flag()) n+=b.variable(3,frameLimit) << width;
    md.toolStart=b.position();
    md.toolBits=n;
    b.skip(n);
}
}
static Metadata prefix(Bits& b,int mode,unsigned version,MixInfo prior,bool associated,bool dialogue,
                       bool defaultInvalidPan=false) {
    Metadata md;
    md.mix=prior;
    if (!version) md.level.dialnorm=-.25*b.get(7);
    if (b.flag()) {
        if (b.flag()) {
            if (!version) loudness(b,md.level,false,true);
            else {
                md.level.dialnorm=-.25*b.get(8);
                if (b.flag()) loudness(b,md.level,true,false);
            }
        }
        if (mode==1) optional(b,5);
        if (mode>1) {
            if (!version && b.flag()) coefficients(b,md.mix,lfe(mode),true);
            if (mode==3 || mode==4) {optional(b,3);optional(b,4);}
            if (mode>=5 && mode<=10 && b.flag()) b.skip(mode<7?2:mode>8?1:0);
            b.skip(4);
        }
        optional(b,1);
    }
    if (version) dialogue=b.flag();
    else if (associated) associatedMix(b,md,!mode);
    md.dialogue=dialogue;
    if (dialogue) {
        if (b.flag()) md.dialogueLimit=3*(1+b.get(2));
        if (b.flag()) {
            auto position=[&](unsigned fallback) {
                auto angle=b.get(8);
                if (angle<240) return angle;
                require(defaultInvalidPan,Error::dialogueAngle);
                ++md.defaultedPans;
                return fallback;
            };
            md.dialoguePan[0]=position(mode?220:0);
            if (mode) {
                md.dialoguePan[1]=position(20);
                md.panSelector=b.get(2);
            }
        }
    }
    if (b.flag() && mode>=0) {
        if (mode!=1) optional(b,1);
        if (mode) {optional(b,1);optional(b,1);}
        if (mode>=3) b.skip(2);
        if (mode==5 || mode==6 || mode>=11) b.skip(2);
        if (mode==7 || mode==8 || mode==15) b.skip(2);
        if (mode==9 || mode==10) b.skip(2);
        if (lfe(mode)) b.skip(1);
    }
    optional(b,4);
    return md;
}
Metadata detail::objectMetadataPrefix(Bits& b) {
    return prefix(b,-1,1,{},false,false);
}
Metadata audioMetadata(Bytes bytes,unsigned mode,unsigned version,MixInfo prior,bool associated,bool dialogue,
                       bool defaultInvalidPan) {
    require(mode<=15 && version<=1);
    Bits b(bytes);
    auto md=prefix(b,int(mode),version,prior,associated,dialogue,defaultInvalidPan);
    tools(b,md,7);
    md.emdf=b.flag();
    if (md.emdf) md.payloads=readEmdf(b);
    md.end=b.position();
    return md;
}
namespace {
void custom(Bits& b,MixInfo& m,unsigned mode,unsigned mask) {
    require(mask<16);
    m.presence=mask;
    m.custom={};
    unsigned top=mask&3;
    const bool four=top==3,back=mask&8,screen=mode>12;
    if (!top || (screen && !back) || !b.flag()) return;
    unsigned count=b.get(2)+1,seen=0;
    while (count--) {
        unsigned out=b.get(back?3:1);
        require(out<5 && !(seen&(1<<out)));
        seen|=1<<out;
        auto& x=m.custom[out];
        if (screen) {
            if (b.flag()) {x.screenLR=customGain(b,true);x.screenC=0;}
            else x.screenC=customGain(b);
        }
        if (out==0 || out==3) {
            x.front=customRoute(b,out==3);
            if (four) x.back=customRoute(b,out==3);
        }
        if (four && (out==1 || out==4)) x.height=customGain(b);
        if (back && out<3) x.surround=customGain(b);
    }
    if (four && back && !screen && !(seen&16)) m.custom[4].height=m.custom[1].height;
}
}
static Metadata readPresentation(Bits& b,int mode,int core,MixInfo prior,unsigned groups,
                                 unsigned presence,const Metadata* dependentOn) {
    require(groups && groups<=512);
    Metadata md;
    md.mix=prior;
    if (dependentOn) md.advancedDE=dependentOn->advancedDE;
    if (b.flag()) {
        unsigned count=b.extended(4)+1;
        require(count && count<=frameLimit);
        b.align();
        auto data=b.take(8*count);
        md.immersive=data.flag();
        if (mode<0) md.commonTiming=data.flag();
        if (data.flag()) {
            if (!md.advancedDE) md.advancedDE.emplace();
            auto& control=*md.advancedDE;
            if (data.flag()) {
                auto& cfg=control.config.emplace();
                cfg.attackMs=data.get(6)*5;
                cfg.releaseMs=data.get(6)*20;
                cfg.ratio=(1+data.get(4))/16.;
            }
            control.offset=int(data.get(6));
            if (control.offset>=32) control.offset-=64;
            control.gain=data.get(5);
        }
    }
    md.level.dialnorm=-.25*b.get(7);
    if (b.flag()) loudness(b,md.level,true,true);
    if (md.advancedDE)
        md.advancedDE->threshold=*md.level.dialnorm-md.level.realTime+md.advancedDE->offset;
    tools(b,md,5);
    if (groups>1 && b.flag()) {
        if (!b.flag()) {
            auto& gains=md.groupGains.emplace();
            for (unsigned i=0;i<groups;++i) {
                unsigned code=b.get(6);
                gains.push_back(code==63?0:std::pow(10.,-.0125*code));
            }
        }
    } else md.groupGains.emplace(groups,1.);
    if (b.flag()) associatedMix(b,md);
    if (mode>=11 && mode<=14) custom(b,md.mix,mode,presence);
    if ((mode>=3 || core>=3) && b.flag())
        coefficients(b,md.mix,lfe(unsigned(mode<0?core:mode)),false);
    const bool object=mode<0 && b.flag();
    const bool immersive=(mode>4 || object) && b.flag();
    auto read=[&](double& dst){if (b.flag()) dst=correction(b);};
    auto layout=[&](ChannelTarget target){read(md.mix.layoutCorrections[unsigned(target)]);};
    if (mode>1 || object) {
        read(md.mix.leftRight.correction);
        read(md.mix.matrix.correction);
    }
    if (mode>4 || object) layout(ChannelTarget::five);
    if (immersive) {
        layout(ChannelTarget::fiveTwo);
        layout(ChannelTarget::seven);
        if (mode>10 || object) {
            layout(ChannelTarget::sevenFour);
            layout(ChannelTarget::sevenTwo);
            layout(ChannelTarget::fiveFour);
        }
    }
    if (core>=5) read(md.mix.coreFiveTwo);
    if (core>=3) {
        read(md.mix.coreFive);
        if (b.flag()) {
            md.mix.coreLR=correction(b);
            md.mix.coreMatrix=correction(b);
        }
    }
    if (object) layout(ChannelTarget::nineFour);
    md.end=b.position();
    return md;
}
Metadata presentationMetadata(Bytes bytes,unsigned mode,MixInfo prior,unsigned groups,unsigned presence,
                              const Metadata* dependentOn) {
    require(mode<=15);
    Bits b(bytes);
    int core=mode>=11 && mode<=14?5+int(lfe(mode)):-1;
    return readPresentation(b,int(mode),core,prior,groups,presence,dependentOn);
}
Metadata objectPresentationMetadata(Bits& b,unsigned groups,int core,MixInfo prior,
                                    const Metadata* dependentOn) {
    require(core==-1 || (core>=3 && core<=6));
    return readPresentation(b,-1,core,prior,groups,0,dependentOn);
}
std::vector<float> stereoMix(std::span<const float> pcm,unsigned mode,bool base,
                             const MixInfo& mix,unsigned method) {
    require(mode<=10 && method<=3,Error::unsupported);
    const unsigned n=mode<=2 ? mode+1 : (mode<=4?5:7)+lfe(mode);
    require(pcm.size()%n==0 && pcm.size()/n<=8192);
    if (!method) method=mix.preferred;
    require(method<=3);
    const auto& entry=method<2?mix.leftRight:mix.matrix;
    const double bass=mix.lfeDb ? std::pow(10.,*mix.lfeDb/20) : 0;
    const double scale=std::exp2(entry.correction/6);
    std::vector<float> out(2*(pcm.size()/n));
    for (unsigned i=0;i<pcm.size()/n;++i) {
        const auto x=pcm.subspan(i*n,n);
        for (unsigned side=0;side<2;++side) {
            double front=x[mode?side:0];
            if (!mode) front*=std::sqrt(.5);
            if (mode>=2) {
                double s=mode>=3?x[3+side]:0,opp=mode>=3?x[4-side]:0;
                if (mode>=5) {
                    if (mode<=6 || base) {
                        s=(s+x[5+side])*std::sqrt(.5);
                        opp=(opp+x[6-side])*std::sqrt(.5);
                    } else front+=x[5+side]*std::sqrt(.5);
                }
                front+=x[2]*entry.center;
                if (lfe(mode)) front+=x.back()*bass;
                if (method<2) front+=s*entry.surround;
                else {
                    double pair=method==2?s+opp:s*std::pow(10.,.09)+opp*std::pow(10.,-.16);
                    front+=(side?pair:-pair)*entry.surround;
                }
                front*=scale;
            }
            float value=float(front);
            require(std::isfinite(value));
            out[i*2+side]=value;
        }
    }
    return out;
}
}
