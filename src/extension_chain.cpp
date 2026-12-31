#include "extension_chain.hpp"
#include "compand.hpp"
#include "dialogue.hpp"
#include <algorithm>

namespace ac4 {
using detail::require;
size_t ExtensionChain::readExtension(Bytes audio,const Spectra& spectra,unsigned base,bool independent) {
    const auto cfg=spectra.config;
    require(cfg.codec==1 || (acpl && (cfg.codec==2 || cfg.codec==3 ||
            (cfg.codec==4 && (cfg.mode<=4 || cfg.mode>=11)))),Error::unsupported);
    require(queue.size()<5 && (!codec || cfg.codec==codec));
    codec=cfg.codec;
    if (cfg.variable) {
        pairs.clear();
        for (unsigned i=0;i<cfg.variable;i+=2)
            pairs.push_back({i,std::min(i+1,cfg.variable-1)});
    } else pairs=aspxGroups(cfg.mode,codec);
    states.resize(pairs.size());
    synthesis.resize(spectra.channels);
    if (skippedSlots) {
        for (auto& channel:synthesis) channel.estimateOrigin(skippedSlots);
        skippedSlots=0;
    }
    size_t at=spectra.consumed;
    Control control{cfg,spectra.compand,{},{},false,{}};
    for (unsigned i=0;i<pairs.size();++i) {
        auto pair=pairs[i];
        require(pair[0]<synthesis.size() && pair[1]<synthesis.size());
        auto item=states[i].read(tables,audio,at,cfg,base,pair[0]==pair[1]?1:2,independent);
        at=item.endBit;
        control.data.push_back(std::move(item));
    }
    queue.push_back(std::move(control));
    return at;
}

size_t ExtensionChain::finish(Bytes audio,const Spectra& spectra,unsigned base,bool additionalBase) {
    require(!queue.empty());
    auto& control=queue.back();
    control.additionalBase=additionalBase;
    const auto& cfg=control.cfg;
    const bool immersive=cfg.mode>=11 && cfg.mode<=14;
    auto at=spectra.consumed;
    if (immersive && cfg.codec==4) {
        require(acpl.has_value());
        control.joint=jointReader.read(*acpl,audio,at,cfg.mode>=13,base/64);
        at=control.joint->endBit;
    } else if (cfg.codec>1) {
        require(acpl.has_value());
        const unsigned n=immersive ? (cfg.mode>=13?6:4) : cfg.mode==1 || cfg.codec==4 ? 1 : 2;
        reader.resize(n);
        processor.resize(n);
        for (auto& r:reader) {
            auto item=r.read(*acpl,audio,at,cfg,base/64);
            at=item.endBit;
            control.coupling.push_back(std::move(item));
        }
    }
    require(at<=audio.size()*8);
    return at;
}

void ExtensionChain::apply(unsigned length,unsigned hz,unsigned wait,std::span<QmfFrame> frames,bool reduced,
                           CoreDialogue* front) {
    require(frames.size()==synthesis.size() && frames.size()<=24);
    const unsigned slots=length/64;
    std::array<std::span<QmfSlot>,24> input;
    for (unsigned c=0;c<frames.size();++c) input[c]=synthesis[c].prepare(frames[c],slots);
    if (queue.size()<=wait) {
        for (unsigned c=0;c<frames.size();++c) std::copy_n(input[c].begin(),slots,frames[c].begin());
        return;
    }
    auto& control=queue.front();
    std::array<const AspxChannel*,24> channels{};
    std::array<const AspxGrid*,24> grids{};
    std::array<unsigned,24> lower{},upper{},cross{};
    require(control.data.size()==pairs.size());
    for (unsigned i=0;i<pairs.size();++i) {
        const auto& packet=control.data[i];
        const auto& grid=packet.grid;
        for (unsigned c:pairs[i]) {
            const bool single=reduced && control.cfg.codec==1 && control.cfg.mode>=13 && c<2;
            const auto& ch=packet.ch[!single && c!=pairs[i][0]];
            channels[c]=&ch;
            grids[c]=&grid;
            cross[c]=grid.high.front();
            lower[c]=ch.signal.front().first*grid.stride;
            upper[c]=ch.signal.back().last*grid.stride;
        }
    }
    const auto& ctl=control.comp;
    require(ctl.count<=5 && ctl.count<=frames.size());
    if (ctl.sync && (ctl.enabled[0] || ctl.average)) {
        require(synchronizedCompand(std::span(input).first(ctl.count),ctl,control.cfg.couplingStart,
                                    std::span(cross).first(ctl.count),std::span(lower).first(ctl.count),
                                    std::span(upper).first(ctl.count)));
    } else if (!ctl.sync) for (unsigned c=0;c<ctl.count;++c) {
        if (!ctl.enabled[c] && !ctl.average) continue;
        auto comp=ctl;
        comp.count=1;
        comp.enabled[0]=ctl.enabled[c];
        require(compandSlots(std::span(input).subspan(c,1),comp,control.cfg.couplingStart,
                             std::span(cross).subspan(c,1),lower[c],upper[c]));
    }
    for (unsigned c=0;c<frames.size();++c) {
        if (channels[c]) synthesis[c].render(tables,control.cfg,*grids[c],*channels[c],hz,frames[c]);
        else std::copy_n(input[c].begin(),slots,frames[c].begin());
    }
    const auto mode=control.cfg.mode;
    if (reduced) {
        require(mode>=11 && mode<=14 && frames.size()>=7);
        if (front && mode>=13 && control.cfg.codec>=3) {
            front->input.assign(frames.begin(),frames.begin()+3);
            const bool joint=control.joint.has_value();
            require(joint?control.joint->controls.size()==4:control.coupling.size()==6);
            for (unsigned c=0;c<2;++c) {
                const auto& source=joint?control.joint->controls[c]:control.coupling[4+c];
                auto& grid=front->grid[c];
                grid.count=source.count;
                grid.steep=source.steep;
                require(grid.count && grid.count<=2);
                for (unsigned j=0;j<grid.count;++j) {
                    grid.times[j]=source.times[j];
                    for (unsigned k=0;k<64;++k) {
                        const auto& p=source.values[j][k];
                        grid.values[j][k]=joint?1-p[2]-p[3]:.5*(1-p[0]);
                    }
                }
            }
        }
        if (control.joint) jointDecoder.applyCore(*acpl,*control.joint,frames,slots);
        else for (unsigned c=0;c<7;++c) {
            const bool post=control.cfg.codec==1 && (c>=3 || (mode>=13 && c<2));
            for (unsigned t=0;t<slots;++t) for (unsigned k=0;k<64;++k)
                frames[c][t][k]*=post && k>=cross[c]?2*.841395:2.;
        }
        queue.pop_front();
        return;
    }
    if (mode>=11 && mode<=14 && control.cfg.codec==1) {
        // II tables 10 and 11. Scale only after envelope reconstruction.
        const bool wide=mode>=13;
        unsigned full=wide?13:11;
        require(frames.size()>=full);
        for (unsigned i=0;i<full;++i) {
            double g=i>=3 && i<11?std::sqrt(2.):!wide || i==2?2.:1.;
            for (unsigned t=0;t<slots;++t) for (auto& x:frames[i][t]) x*=g;
        }
    }
    if (!control.coupling.empty()) couple(control,slots,frames);
    if (control.joint) jointDecoder.apply(*acpl,*control.joint,frames,slots);
    queue.pop_front();
}

void ExtensionChain::couple(Control& ctrl,unsigned slots,std::span<QmfFrame> q) {
    const auto& cfg=ctrl.cfg;
    const auto m=cfg.mode;
    auto apply=[&](unsigned i,unsigned a,unsigned b,unsigned variant) {
        require(i<processor.size() && i<ctrl.coupling.size() && a<q.size() && b<q.size());
        processor[i].pair(*acpl,ctrl.coupling[i],q[a],q[b],slots,cfg.couplingStart,variant);
    };
    auto gain=[&](unsigned c,double factor) {
        require(c<q.size());
        for (unsigned t=0;t<slots;++t) for (auto& z:q[c][t]) z*=factor;
    };
    if (m==1) apply(0,0,1,0);
    else if (cfg.codec==4) processor[0].field(*acpl,ctrl.coupling[0],q,slots);
    else if (m<=10) {
        const bool surround=m>=5 && (m<=6 || ctrl.additionalBase);
        for (unsigned i=0;i<2;++i) {
            apply(i,(surround?3:0)+i,(m>=5?5:3)+i,i);
            gain(3+i,std::sqrt(2.));
            if (m>=5) gain(5+i,std::sqrt(2.));
        }
    } else {
        for (unsigned i=0;i<4;++i) apply(i,i+3,i+7,i/2);
        for (unsigned c=3;c<=10;++c) gain(c,std::sqrt(2.));
        gain(2,2);
        for (unsigned c=0;c<2;++c) {
            if (m>=13) {
                apply(4+c,c,11+c,2);
                std::swap(q[c],q[11+c]);
            } else gain(c,2);
        }
    }
}
}
