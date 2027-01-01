#include "playback.hpp"
#include "mix.hpp"
#include <cmath>
#include <algorithm>
namespace ac4 {
using namespace detail;
Playback::Playback(Bytes data,PlaybackOptions options,bool reducedMode):
    books(data),selection(options),reduced(reducedMode) {
    require(!reduced || !options.channels || *options.channels==ChannelTarget::five ||
            *options.channels==ChannelTarget::fiveTwo,Error::unsupported);
    require(!options.target || (*options.target>=-64 && *options.target<=0));
    require(!options.stereo || (*options.stereo<=3 && !options.channels));
    if (options.channels) channelWidth(*options.channels,false);
    require(options.enhancement>=0 && options.enhancement<=12);
    require(options.dialogueDb<=12 && options.associatedDb<=0);
    require(!options.fullScale || (*options.fullScale>0 && std::isfinite(*options.fullScale)));
}
void Playback::submit(Bytes audio,Bytes program,const Presentation& p,const Group& group,
                       unsigned slots,bool independent,bool modern,unsigned unit) {
    require(queue.size()<5 && !group.audio.empty());
    const auto& a=group.audio.front();
    require(a.channelMode.has_value(),Error::unsupported);
    const unsigned mode=*a.channelMode;
    const bool associated=group.classifier==2 || group.classifier==3 || group.classifier==5;
    auto stream=audioMetadata(audio,mode,a.version,last.mix,associated,group.classifier==4);
    const bool isolated=p.config==1 || p.config==4;
    require(!isolated || p.groups.size()>1);
    const unsigned groups=unsigned(p.groups.size())-isolated;
    auto controls=modern && unit?last:modern?presentationMetadata(program,mode,last.mix,groups,a.presence.value_or(15),
                                            p.independent?nullptr:&last):stream;
    enqueue(audio,program,p,a,stream,controls,mode,slots,independent,modern,false,unit);
}
void Playback::enqueue(Bytes audio,Bytes program,const Presentation& p,const Audio& a,
                       const Metadata& stream,const Metadata& controls,unsigned drcMode,
                       unsigned slots,bool independent,bool modern,bool mixed,unsigned unit) {
    require(queue.size()<5 && a.channelMode);
    require((p.factor==1 || p.factor==2 || p.factor==4) && slots && slots<=32/p.factor);
    require(unit==nextUnit && unit<p.factor && (!unit || period==p.factor*slots));
    const unsigned mode=*a.channelMode;
    Packet packet;
    packet.info=controls;
    auto& info=packet.info;
    require(info.level.dialnorm.has_value());
    const auto level=selection.target.value_or(*info.level.dialnorm);
    if (!mixed && selection.target) packet.gain=info.level.gain(level);
    if (!mixed && selection.realTime) packet.gain*=info.level.realTimeGain();
    if (selection.dynamics || selection.enhancement) {
        Bits body(audio);
        body.skip(stream.toolStart);
        auto tools=body.take(stream.toolBits);
        if (modern) {
            // II 4.8.6 selects the presentation DRC. For sus_ver zero consume
            // the embedded DRC with separate history to locate dialogue data.
            if (!a.version)
                embeddedDynamics.read(tools,books,mode,slots,independent,level,selection.headphones);
            // II 6.2.2 and I table 169. The single presentation
            // gain set covers the entire transmission. A 256-sample
            // update may straddle a 384-sample element boundary.
            if (!unit) {
                Bits data(program);
                data.skip(info.toolStart);
                auto drc=data.take(info.toolBits);
                programGains=dynamics.read(drc,books,drcMode,slots*p.factor,
                                           p.independent,level,selection.headphones);
                require(!drc.remaining());
            }
            packet.drc=programGains;
            packet.drc.durationSlots=slots*p.factor;
            packet.drc.firstSlot=slots*unit;
            if (unit) packet.drc.reset=false;
        } else packet.drc=dynamics.read(tools,books,mode,slots,independent,level,selection.headphones);
        packet.dialogue=dialogue.read(tools,books,mode,independent,reduced);
        require(!tools.remaining());
        if (!selection.dynamics) packet.drc={};
        // II 4.8.3.16 applies direct gains to the channels present in
        // each element. A mono element occupies C of a larger layout.
        if (mixed && modern && packet.drc.active) {
            if (packet.drc.config && !mode && drcMode>=3)
                for (unsigned k=0;k<4;++k) for (unsigned t=0;t<8;++t)
                    packet.drc.db[0][k][t]=packet.drc.db[1][k][t];
        }
        require(!selection.enhancement || !info.advancedDE,Error::unsupported);
    }
    period=slots*p.factor;
    nextUnit=(unit+1)%p.factor;
    last=info;
    if (queue.empty()) mix=last.mix;
    queue.push_back(std::move(packet));
}
std::array<double,32> Playback::sideChain(std::span<const QmfFrame> q,unsigned slots,unsigned mode,
                                           const DrcFrame& drc,const Metadata& info) const {
    require(!q.empty() && slots<=32 && info.level.dialnorm);
    std::array<double,32> levels{};
    const auto& curve=drc.curve;
    if (curve && (curve->boost || curve->cut)) {
        require(selection.fullScale.has_value(),Error::unsupported);
        const double offset=*info.level.dialnorm+20*std::log10(*selection.fullScale);
        for (unsigned t=0;t<slots;++t) {
            double sum=0;
            unsigned count=0;
            for (unsigned c=0;c<q.size();++c) {
                if (reduced && c>=7 && (mode%2 || c+1!=q.size())) continue;
                for (const auto& v:q[c][t]) sum+=std::norm(v);
                ++count;
            }
            levels[t]=10*std::log10(std::max(1e-30,sum/(4096*count)))-offset;
        }
    }
    return levels;
}
void Playback::apply(std::span<QmfFrame> q,unsigned slots,unsigned delay,unsigned hz,unsigned mode,
                     bool base,std::span<const QmfFrame> isolated,const CoreDialogue* front) {
    require(slots<=32 && delay<=4 && !q.empty() && q.size()<=24 && !queue.empty());
    auto& packet=queue.front();
    if (queue.size()<=delay) {
        // There is no preceding loudness value at startup. Extend the
        // first programme gain backwards over any audible filter priming.
        // Keep time-varying DRC and dialogue on their own control clock.
        if (packet.gain!=1.) for (auto& channel:q) for (unsigned t=0;t<slots;++t)
            for (auto& band:channel[t]) band*=packet.gain;
        return;
    }
    mix=packet.info.mix;
    auto levels=sideChain(q,slots,mode,packet.drc,packet.info);
    if (selection.enhancement) {
        const auto& d=packet.dialogue;
        // I 5.7.8. The waveform input is packed by transmitted parameter
        // subset. The diagonal form needs the corresponding L, R, C columns.
        std::vector<QmfFrame> mapped;
        if (d.share && !isolated.empty() && !(d.method&1) && !d.mid) {
            require(isolated.size()==d.count,Error::unsupported);
            mapped.resize(3);
            for (unsigned i=0;i<d.count;++i) mapped[d.route[i]]=isolated[i];
            isolated=mapped;
        } else if (d.share) require(isolated.size()==1,Error::unsupported);
        if (front && !front->input.empty()) {
            require(reduced && (mode==13 || mode==14) && isolated.empty());
            enhance.applyCore(d,q,slots,selection.enhancement,*front);
        } else {
            require(mode!=15 || q.size()==24);
            enhance.apply(d,mode==15?q.subspan(2,3):q,slots,selection.enhancement,isolated);
        }
    }
    compressor.apply(packet.drc,q,mode,base,slots,hz,packet.gain,std::span(levels).first(slots));
    queue.pop_front();
}
std::vector<float> detail::coreSpeakers(std::span<const float> pcm,unsigned mode,
                                        const MixInfo& mix,bool height,double gain) {
    require(mode>=11 && mode<=14 && mix.presence<16);
    const bool low=!(mode%2);
    const unsigned n=7+low,width=(height?7:5)+low,top=mix.presence&3;
    require(pcm.size()%n==0 && pcm.size()/n<=8192);
    const auto& route=mix.custom[unsigned(height)];
    require(route.front.speaker==0 || route.front.speaker==3);
    const auto root=std::sqrt(2.);
    const double back=root*(mix.presence&8?route.surround:1.);
    const double up=root*(top==3?route.height:1.);
    std::vector<float> out(pcm.size()/n*width);
    for (unsigned j=0;j<pcm.size()/n;++j) {
        std::array<double,8> row{};
        auto x=std::span(pcm).subspan(j*n,n);
        if (low) row[width-1]=x.back();
        if (mix.presence&4) row[2]=x[2];
        for (unsigned c=0;c<2;++c) {
            row[c]=x[c];
            row[3+c]=back*x[3+c];
            if (!top) continue;
            if (height) row[5+c]=up*x[5+c];
            else row[route.front.speaker+c]+=root*route.front.gain*x[5+c];
        }
        for (unsigned c=0;c<width;++c) {
            out[j*width+c]=float(row[c]*gain);
            require(std::isfinite(out[j*width+c]));
        }
    }
    return out;
}
std::vector<float> Playback::renderCore(std::vector<float> pcm,unsigned mode) const {
    require(mode>=11 && mode<=14 && mix.presence<16);
    if (!selection.stereo && !selection.channels) return pcm;
    const bool low=!(mode%2),height=selection.channels==ChannelTarget::fiveTwo;
    require(!selection.channels || height || *selection.channels==ChannelTarget::five,Error::unsupported);
    const double gain=selection.stereo?1.:std::exp2((height?mix.coreFiveTwo:mix.coreFive)/6);
    auto out=coreSpeakers(pcm,mode,mix,height,gain);
    if (!selection.stereo) return out;
    auto stereo=mix;
    stereo.leftRight.correction=mix.coreLR;
    stereo.matrix.correction=mix.coreMatrix;
    return stereoMix(out,low?4:3,false,stereo,*selection.stereo);
}
std::vector<float> Playback::render(std::vector<float> pcm,unsigned mode,bool base,bool legacy) const {
    if (selection.channels && mode<=10)
        return conventionalMix(pcm,mode,base,mix,*selection.channels,legacy);
    if ((selection.channels || selection.stereo) && mode>=11 && mode<=14) {
        // Convert decoded carrier order to the horizontal-first order of
        // the speaker matrix. Keep the unrendered output in carrier order.
        require(pcm.size()%mode==0);
        for (size_t i=0;i<pcm.size();i+=mode) {
            std::swap(pcm[i+5],pcm[i+7]);
            std::swap(pcm[i+6],pcm[i+8]);
        }
    }
    if (selection.channels) return customMix(pcm,mode,mix,*selection.channels);
    if (!selection.stereo) return pcm;
    if (mode>=11 && mode<=14) {
        // A stereo request uses the stereo correction only.
        auto intermediate=mix;
        intermediate.layoutCorrections.fill(0);
        auto five=customMix(pcm,mode,intermediate,ChannelTarget::five);
        return stereoMix(five,(mode&1)?3:4,false,mix,*selection.stereo);
    }
    return stereoMix(pcm,mode,base,mix,*selection.stereo);
}
}
