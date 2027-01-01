#include "prediction.hpp"
#include "extend.hpp"
#include "bits.hpp"
#include <algorithm>
#include <numeric>
#include <cmath>
#include <numbers>
#include <memory>

namespace ac4 {
using detail::require;
namespace {
using C=std::complex<double>;
using Gains=std::array<double,64>;
using Edges=std::vector<unsigned>;
using Window=std::array<QmfSlot,38>;
struct Patch {unsigned target,source,size;};

void check(const AspxGrid& g,const AspxChannel& ch,unsigned n) {
    require(g.stride==(n>16?2u:1u) && g.slots==n/g.stride);
    const auto valid=[](const Edges& row,unsigned size) {
        require(row.size()>=2 && row.size()<=size && row.front()>0 && row.back()<=64);
        for (size_t j=1;j<row.size();++j) require(row[j]>row[j-1]);
    };
    valid(g.master,23); valid(g.low,12); valid(g.high,23); valid(g.noise,6);
    require(g.master.front()<=g.high.front() && g.master.back()==g.high.back());
    for (auto row:{&g.low,&g.noise})
        require(row->front()==g.high.front() && row->back()==g.high.back());
    require(!ch.signal.empty() && ch.signal.size()<=5 && !ch.noise.empty() && ch.noise.size()<=2);
    for (auto row:{&ch.signal,&ch.noise}) {
        auto pos=ch.signal.front().first;
        require(pos<=3);
        for (const auto& e:*row) {
            require(e.first==pos && e.last>pos && e.last<=g.slots+3);
            pos=e.last;
            for (auto x:e.value) require(x>=0 && x<=1e90);
        }
        require(pos>=g.slots && pos==ch.signal.back().last);
    }
    for (auto x:ch.tna) require(x<4);
}

std::vector<Patch> patches(const AspxGrid& g,bool scale,unsigned hz) {
    const auto& edges=g.master;
    const auto start=edges.front(),end=edges.back(),goal=hz==48000?43u:46u;
    unsigned lower=start,upper=g.high.front();
    auto target=std::lower_bound(edges.begin(),edges.end(),std::min(goal,end));
    std::vector<Patch> parts;
    // Each iteration must advance a border, change the goal, or retry
    // with the extended lower limit. Never loop on an invalid grid.
    for (unsigned attempts=0;upper<end;++attempts) {
        require(attempts<32);
        auto it=target;
        unsigned odd;
        for (;;) {
            odd=(*it+start)%2;
            if (*it+odd+(scale?4:2)<=start+lower) break;
            require(it!=edges.begin());
            --it;
        }
        const auto next=*it;
        if (next>upper) {
            require(start>=odd+next-upper);
            parts.push_back({upper,start-odd-(next-upper),next-upper});
            upper=lower=next;
        } else lower=g.high.front();
        if (*target-next<3) target=edges.end()-1;
    }
    if (parts.size()>1 && parts.back().size<3) parts.pop_back();
    require(!parts.empty() && parts.size()<=5);
    return parts;
}

Edges limiter(const Edges& low,const std::vector<Patch>& patches) {
    Edges out=low;
    for (unsigned j=1;j<patches.size();++j) out.push_back(patches[j].target);
    std::sort(out.begin(),out.end());
    const auto fixed=[&](unsigned x) {
        if (x==patches.back().target+patches.back().size) return true;
        return std::any_of(patches.begin(),patches.end(),[&](auto p){return p.target==x;});
    };
    for (size_t i=1;i<out.size();) {
        const auto a=out[i-1],b=out[i];
        if (a==b) out.erase(out.begin()+i);
        else if (std::log2(double(b)/a)>=.245 || (fixed(a) && fixed(b))) ++i;
        else out.erase(out.begin()+i-unsigned(fixed(b)));
    }
    // The final two bands can be unpatched, but are still in the signal range.
    if (out.back()!=low.back()) out.push_back(low.back());
    return out;
}

Gains flatten(const Window& x,unsigned n,unsigned a,unsigned z) {
    // Least-squares projection onto the first four discrete polynomials
    // on a symmetric grid. Even and odd powers are orthogonal.
    Gains power{},result{};
    double sum=0,s2=0,s4=0;
    for (unsigned j=0;j<n;++j) {
        for (unsigned t=a;t<z;++t) power[j]+=std::norm(x[t][j]);
        power[j]=10*std::log10(1+power[j]/(z-a));
        sum+=power[j];
        const double y=2.*j+1-n;
        s2+=y*y;
        s4+=y*y*y*y;
    }
    require(n>=4);
    for (unsigned order=1;order<=3;++order) {
        Gains basis{};
        double den=0,num=0;
        for (unsigned j=0;j<n;++j) {
            const double y=2.*j+1-n;
            basis[j]=order==1?y:order==2?y*y-s2/n:y*(y*y-s4/s2);
            den+=basis[j]*basis[j];
            num+=basis[j]*(power[j]-sum/n);
        }
        require(den>0);
        for (unsigned j=0;j<n;++j) result[j]+=basis[j]*num/den;
    }
    // The fitted deviation is slope minus mean, in dB. Cancel it
    // with the amplitude gain of I 5.7.6.4.1.2, pseudocode 85.
    for (auto& y:result) y=std::pow(10.,-y/20);
    return result;
}

struct Levels {Gains gain{},sine{},noise{};};
Levels levels(const Window& hi,const AspxGrid& g,const AspxChannel& ch,unsigned j,
              const Edges& limits,bool interpolate,bool limit,bool carry,
              std::array<bool,64>& tone) {
    const auto& e=ch.signal[j];
    const auto& noise=ch.noise[ch.noise.size()==2 && e.first>=ch.noise[1].first];
    const auto& edges=e.high?g.high:g.low;
    const auto begin=e.first*g.stride,end=e.last*g.stride;
    const bool attack=int(j)==ch.pointer || (!j && carry);
    Gains power{};
    Levels out;
    for (unsigned i=0;i+1<edges.size();++i) {
        const auto a=edges[i],z=edges[i+1];
        double sum=0;
        bool present=false;
        for (unsigned k=a;k<z;++k) {
            for (unsigned t=begin;t<end;++t) power[k]+=std::norm(hi[t][k]);
            // I 5.7.6.4.2.1 averages over QMF samples. Table 192
            // permits two such samples per envelope time slot.
            power[k]/=end-begin;
            sum+=power[k];
            present|=tone[k];
        }
        for (unsigned k=a;k<z;++k) {
            if (!interpolate) power[k]=sum/(z-a);
            const double s=e.value[k],r=noise.value[k],v=s/(1+r);
            out.sine[k]=tone[k]?std::sqrt(v):0;
            // Match the noise energy budget in pseudocode 99 even when
            // the limiter is off. Assembly still advances the table.
            out.noise[k]=attack || tone[k]?0.:std::sqrt(v*r);
            out.gain[k]=std::sqrt((present?v*r:attack?s:v)/(1+power[k]));
        }
    }
    if (!limit) return out;
    for (unsigned i=0;i+1<limits.size();++i) {
        const unsigned a=limits[i],z=limits[i+1];
        double target=0,energy=1e-12,adjusted=1e-12;
        for (unsigned k=a;k<z;++k) {target+=e.value[k]; energy+=power[k];}
        const double maximum=std::min(1e5,1.41254*std::sqrt(target/energy));
        for (unsigned k=a;k<z;++k) {
            if (out.gain[k]>maximum) {
                out.noise[k]*=maximum/out.gain[k];
                out.gain[k]=maximum;
            }
            adjusted+=power[k]*out.gain[k]*out.gain[k]+out.sine[k]*out.sine[k];
            if (!out.sine[k] && !attack) adjusted+=out.noise[k]*out.noise[k];
        }
        const double boost=std::min(1.584893192,std::sqrt((1e-12+target)/adjusted));
        for (unsigned k=a;k<z;++k) {
            out.gain[k]*=boost;
            out.sine[k]*=boost;
            out.noise[k]*=boost;
        }
    }
    return out;
}
}

std::span<QmfSlot> AspxSynthesis::prepare(const QmfFrame& x,unsigned count) {
    require(count==6 || count==8 || count==12 || count==15 || count==16 ||
            count==24 || count==30 || count==32);
    require(!slots || slots==count);
    slots=count;
    delay=slots>16?6:3;
    std::copy_n(tail.begin(),delay,input.begin());
    std::copy_n(x.begin(),slots,input.begin()+delay);
    std::copy_n(x.begin()+slots-delay,delay,tail.begin());
    return std::span(input).first(slots+delay);
}

void AspxSynthesis::render(const AspxTables& plan,const ExtensionConfig& cfg,const AspxGrid& g,
                           const AspxChannel& ch,unsigned hz,QmfFrame& out) {
    require(slots && (hz==48000 || hz==44100));
    check(g,ch,slots);
    const auto a=ch.signal.front().first*g.stride,z=ch.signal.back().last*g.stride;
    const unsigned cross=g.high.front(),end=g.high.back();
    for (unsigned t=0;t<slots+delay;++t) for (auto v:input[t]) require(std::abs(v)<1e60);
    // 75 and 86 read the earlier, already companded low band. Restore
    // it after detection, before computing covariances across the border.
    for (unsigned t=0;t<std::min(a,buffered);++t)
        std::copy_n(overhang[t].begin(),std::min(priorCross,cross),input[t].begin());
    auto parts=patches(g,cfg.scale,hz);
    const auto limits=limiter(g.low,parts);
    if (priorMaster!=g.master) noise=0;
    // A cold entry otherwise restarts the noise sequence at the cut.
    // With a stable grid, consecutive envelope borders telescope. Each
    // elapsed slot advances one sinusoid step and (end-cross) noise draws.
    // A prior grid change is unknowable without replaying the payloads.
    if (skippedSlots && priorMaster.empty()) {
        const unsigned elapsed=(skippedSlots+a)%512;
        noise=elapsed*(end-cross)%512;
        phase=(1+elapsed)%4;
    }
    priorMaster=g.master;
    for (unsigned i=0;i+1<g.noise.size();++i) {
        const double target=plan.chirp[modes[i]][ch.tna[i]];
        modes[i]=ch.tna[i];
        const double x=std::lerp(chirps[i],target,target<chirps[i]?.75:.90625);
        chirps[i]=x<.015625?0:x;
    }
    const auto scratch=std::make_unique<Window>();
    auto& high=*scratch;
    Gains slope{};
    if (cfg.preflat) slope=flatten(input,cross,a,z);
    std::array<detail::Prediction,64> coeff{};
    for (unsigned k=0;k<g.master.front();++k)
        coeff[k]=detail::predict([&](unsigned j){
            if (j<4) return predict[j][k];
            require(j-4<input.size());
            return input[j-4][k];
        },slots+delay);
    unsigned group=0;
    for (auto part:parts) for (unsigned i=0;i<part.size;++i) {
        const auto k=part.target+i,p=part.source+i;
        if (k==g.noise[group+1]) ++group;
        const auto r=chirps[group];
        for (unsigned t=a;t<z;++t) {
            const C y=t>=2?input[t-2][p]:predict[t+2][p];
            const C w=t>=4?input[t-4][p]:predict[t][p];
            high[t][k]=(input[t][p]+r*coeff[p].a*y+r*r*coeff[p].b*w)*(cfg.preflat?slope[p]:1.);
            require(std::abs(high[t][k])<1e100);
        }
    }
    std::copy_n(input.begin()+slots-4,4,predict.begin());
    // I 5.7.6.5.2. Time masks start at QMF slot zero, even when the
    // previous signal envelope extends into this frame. Resolve those
    // slots now, before replacing the saved tail with the next one.
    for (unsigned t=0;t<a;++t) {
        if (t<buffered) out[t]=overhang[t];
        else {
            out[t]={};
            std::copy_n(input[t].begin(),cross,out[t].begin());
        }
        if (ch.time[t/g.stride]) {
            const auto low=t<buffered?priorCross:cross;
            const auto high=t<buffered?priorEnd:end;
            std::copy(input[t].begin()+low,input[t].begin()+high,out[t].begin()+low);
        }
    }
    buffered=z-slots;
    priorCross=cross;
    priorEnd=end;
    std::array<bool,64> tones{};
    for (unsigned j=0;j<ch.signal.size();++j) {
        const auto& e=ch.signal[j];
        for (unsigned i=0;i+1<g.high.size();++i) {
            unsigned k=(g.high[i]+g.high[i+1])/2;
            tones[k]=ch.harmonic[i] && (int(j)>=ch.pointer || carriedSine || harmonic[k]);
        }
        const auto level=levels(high,g,ch,j,limits,cfg.interpolate,cfg.limit,carriedSine,tones);
        for (unsigned t=e.first*g.stride;t<e.last*g.stride;++t) {
            auto& slot=t<slots?out[t]:overhang[t-slots];
            slot={};
            std::copy_n(input[t].begin(),cross,slot.begin());
            const auto wave=std::polar(1.,std::numbers::pi*.5*phase);
            phase=(phase+1)%4;
            unsigned band=0;
            for (unsigned k=cross;k<end;++k) {
                if (k==g.high[band+1]) ++band;
                noise=(noise+1)%512;
                const auto center=(g.high[band]+g.high[band+1])/2;
                C y=level.gain[k]*high[t][k]+level.noise[k]*plan.noise[noise]+
                    level.sine[k]*(k%2?std::conj(wave):wave);
                if (t<slots && ch.time[t/g.stride]) y=input[t][k];
                else if (ch.frequency[band] && !tones[center]) y+=input[t][k];
                require(std::abs(y)<1e110);
                slot[k]=y;
            }
        }
    }
    harmonic=tones;
    carriedSine=ch.pointer==int(ch.signal.size());
}
}
