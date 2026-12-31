#include "scene.hpp"
#include <algorithm>
#include <bit>
#include <tuple>
#include <cmath>
#include <numeric>
namespace ac4 {
using detail::require;
IsfPlan::IsfPlan(Bytes bytes) {
    require(bytes.size()==packSize);
    detail::Bits b(bytes);
    data.reserve(packSize/8);
    while (b.remaining()) {
        uint64_t hi=b.get(32);
        double x=std::bit_cast<double>((hi<<32)|b.get(32));
        require(std::abs(x)<=8);
        data.push_back(x);
    }
}
std::span<const double> IsfPlan::weights(unsigned system,unsigned ordinal,unsigned layout) const {
    require(system<6 && layout<10);
    unsigned first=0;
    for (unsigned i=0;i<=system;++i) {
        const unsigned rows=i==0?4:i==1?8:i==2?10:i==3?14:i==4?15:30;
        if (i<system) {first+=83*rows;continue;}
        require(ordinal<rows);
        for (unsigned j=0;j<=layout;++j) {
            unsigned width=j?channelWidth(ChannelTarget(j-1),false):2;
            if (j==layout) return std::span(data).subspan(first+width*ordinal,width);
            first+=width*rows;
        }
    }
    throw Error::malformed;
}
std::span<const Anchor> renderOrder(unsigned width) noexcept {
    using enum Anchor;
    static constexpr Anchor surround[]={Left,Right,Center,Lfe,SideLeft,SideRight,
        BackLeft,BackRight,TopFrontLeft,TopFrontRight,TopBackLeft,TopBackRight};
    static constexpr Anchor wide[]={Left,Right,Center,Lfe,SideLeft,SideRight,
        BackLeft,BackRight,WideLeft,WideRight,TopFrontLeft,TopFrontRight,
        TopSideLeft,TopSideRight,TopBackLeft,TopBackRight};
    if (width==6 || width==12) return std::span(surround).first(width);
    if (width==16) return wide;
    return {};
}
Scene::Scene(unsigned count,Bytes matrices,unsigned d,std::optional<unsigned> index,Screen target,Fade law)
    :fade(law),screen(target),n(count),delay(d),trim(index) {
    require(!renderOrder(n).empty() && d<=8192 && (!index || *index<9));
    require(screen.x>=0 && screen.x<=1 && screen.z>=-1 && screen.z<=1 &&
            screen.width>=0 && screen.width<=1 && screen.height>=0 && screen.height<=1);
    if (!matrices.empty()) isf.emplace(matrices);
}
namespace {
using Gains=std::array<double,16>;
double amplitude(const Gains& v) {
    return std::sqrt(std::inner_product(v.begin(),v.end(),v.begin(),0.));
}
void normalize(Gains& v,double gain) {
    double a=amplitude(v);
    require(std::isfinite(a) && std::isfinite(gain));
    if (a>0) for (auto& x:v) x=x/a*gain;
}
bool allowed(unsigned i,unsigned n,unsigned zone) {
    const bool back=n==6?i==4 || i==5:i==6 || i==7,side=n>6 && (i==4 || i==5);
    if (i==3) return false;
    switch (zone) {
        case 0: return true;
        case 1: return !back;
        case 2: return !side;
        case 3: return back || i==2;
        case 4: return i<=2;
        case 5: return side || back;
        case 6: return i<=2 || (n>6 && i>=8 && i<=(n==12?9u:11u));
        default: throw Error::malformed;
    }
}
// TS 103 448 5.1–5.3. The six and twelve lane interfaces correspond to
// configurations 1 and 3. Use the local lane order throughout.
using Position=std::array<double,3>;
struct Target {
    Position at;
    unsigned lane;
};
struct Room {
    std::array<Target,11> speakers{};
    unsigned count{};
    Room(unsigned n,unsigned zone,bool height) {
        require((n==6 || n==12) && zone<=6);
        auto add=[&](unsigned i,double x,double y,double z=0) {
            speakers[count++]={{x,y,z},i};
        };
        if (zone!=3 && zone!=5) {add(0,0,0);add(1,1,0);}
        if (zone!=5) add(2,.5,0);
        for (unsigned c=0;c<2;++c) {
            if (zone!=4 && (n==6 || (zone!=2 && zone!=3))) add(4+c,c,.5);
            if (n==6) continue;
            if (zone!=1 && zone!=4) add(6+c,c,1);
            if (height) {
                add(8+c,.25+.5*c,.25,1);
                add(10+c,.25+.5*c,.75,1);
            }
        }
    }
    // X neighbours must share Y and Z, Y neighbours only Z.
    double weight(unsigned i,unsigned axis,double value) const {
        const auto& pos=speakers[i].at;
        const double x=pos[axis];
        if (x==value) return 1;
        double gap=std::numeric_limits<double>::infinity();
        for (unsigned k=0;k<count;++k) {
            const auto& q=speakers[k].at;
            if ((axis<2 && pos[2]!=q[2]) || (!axis && pos[1]!=q[1])) continue;
            if ((value-x)*(q[axis]-x)>0) gap=std::min(gap,std::abs(q[axis]-x));
        }
        const double u=std::abs(x-value)/gap;
        return u>=1?0:std::cos(std::numbers::pi*.5*u);
    }
    Gains point(const Position& pos) const {
        Gains g{};
        for(unsigned i=0;i<count;++i)
            g[speakers[i].lane]=weight(i,0,pos[0])*weight(i,1,pos[1])*weight(i,2,pos[2]);
        return g;
    }
    Gains spread(Position pos,Position size) const;
};

// 5.1.4. Enumerate the eligible 22.2 targets. Resolve ties independently
// of the output layout or the local interleaving order.
Position snap(Position pos,unsigned zone,bool elevation) {
    Position best{};
    auto score=std::tuple{1e9,0,0.,0.,0.};
    auto visit=[&](double x,double y,double z) {
        const double dx=(x-pos[0])*.25,dy=(y-pos[1])*2,dz=z-pos[2];
        const int order=x==.5 && y==0?(z==0?0:z>0?1:2):3;
        auto key=std::tuple{dx*dx+dy*dy+32*dz*dz,order,-z,-y,x};
        if (key<score) {score=key;best={x,y,z};}
    };
    if (elevation) for(double x:{.25,.5,.75})
        for(double y:{.25,.5,.75}) visit(x,y,1);
    for(double x:{0.,.5,1.}) {
        if (elevation) visit(x,0,-1);
        if (zone!=5 && (zone!=3 || x==.5)) visit(x,0,0);
        if (zone!=1 && zone!=4) visit(x,1,0);
        if (x==.5 || zone==2 || zone==3 || zone==4) continue;
        visit(x,.5,0);
        if (zone!=5) visit(x,.2929,0);
    }
    return best;
}

// 5.2.3, pseudocodes 7–14. Use a separable virtual grid and retain
// each axis sum for the six boundary faces.
Gains Room::spread(Position pos,Position size) const {
    auto scale=[](double x) {
        if (x<1e-5) return 0.;
        if (x<=.2) return 1.5*x;
        if (x<=.5) return (14*x-1)/6;
        return x<=.75?3.2*x-.6:4*x-1.2;
    };
    auto centre=point(pos);
    pos[2]=std::max(0.,pos[2]);
    for (double& s:size) s=scale(s);
    auto sorted=size;
    std::sort(sorted.begin(),sorted.end());
    const double effective=(sorted[0]+2*sorted[1]+6*sorted[2])/9;
    const double p=6-4*std::max(0.,effective-.5)/2.3;
    double fade=1;
    std::array<Gains,3> sums{},faces{};
    for (unsigned d=0;d<3;++d) {
        const unsigned steps=d==2?7:19;
        const double width=std::max(size[d],2./steps);
        fade*=std::min(1.,std::min(pos[d],1-pos[d])/std::max(.2,width));
        for (unsigned s=0;s<=steps;++s) {
            const auto x=double(s)/steps;
            const double a=1.5*(x-pos[d])/width;
            const double w=std::pow(10.,-a*a*a*a);
            for (unsigned i=0;i<count;++i) {
                const auto j=speakers[i].lane;
                auto term=std::pow(weight(i,d,x)*w,p);
                sums[d][j]+=term;
                if (!s || s==steps) faces[d][j]+=term;
            }
        }
    }
    Gains inside{},boundary{},g{};
    for (auto& target:std::span(speakers).first(count)) {
        unsigned j=target.lane;
        inside[j]=std::pow(sums[0][j]*sums[1][j]*sums[2][j],1/p);
        for (unsigned d=0;d<3;++d)
            boundary[j]+=faces[d][j]*sums[(d+1)%3][j]*sums[(d+2)%3][j];
    }
    auto unit=[](Gains& v) {
        const double r=std::max(1e-5,amplitude(v));
        for (double& x:v) x/=r;
    };
    unit(inside);unit(boundary);
    for (unsigned j=0;j<g.size();++j) g[j]=std::pow(boundary[j]+fade*inside[j],1/p);
    unit(g);
    if (effective<.2) {
        double a=effective*2.5*std::numbers::pi;
        for (unsigned j=0;j<g.size();++j) g[j]=std::cos(a)*centre[j]+std::sin(a)*g[j];
        unit(g);
    }
    return g;
}

Gains spatial(unsigned n,const ObjectProperties& o,const ObjectTrim& trim,Screen screen) {
    Position pos{o.x,o.y,o.z};
    require(o.x>=0 && o.x<=1 && o.y>=0 && o.y<=1 && o.z>=-1 && o.z<=1 &&
            o.divergence>=0 && o.divergence<=1 && o.screen>=0 && o.screen<=1 &&
            o.depth>=0 && o.depth<=2 && o.zone<=6 && trim.mode<=2);
    for (double x:o.width) require(x>=0 && x<=1);
    if (o.screen>0) {
        const double t=o.screen*(1-std::pow(o.y,o.depth));
        pos[0]=std::clamp(std::lerp(o.x,(o.x-.5)*screen.width+screen.x,t),0.,1.);
        if (n==12) pos[2]=std::clamp(std::lerp(o.z,o.z*screen.height+screen.z,t),-1.,1.);
    }
    if (n==12 && !o.elevation) pos[2]=0;
    const bool snapped=o.snap && !o.screen;
    if (snapped) pos=snap(pos,o.zone,o.elevation);
    Room room(n,o.zone,o.elevation);
    Gains g{};
    if (!snapped && o.divergence>0) {
        auto a=pos,b=pos;
        const double delta=std::min({o.divergence/2,pos[0],1-pos[0]});
        a[0]-=delta;b[0]+=delta;
        g=room.point(a);
        auto h=room.point(b);
        for(unsigned j=0;j<n;++j) g[j]+=h[j];
        normalize(g,1);
    } else if (!snapped && o.width!=Position{}) g=room.spread(pos,o.width);
    else g=room.point(pos);
    double db=0;
    if (trim.mode==0 && n==6)
        db=-3*std::min(1.,pos[1]/.6+std::max(0.,(std::abs(pos[2])-.2)/.8));
    if (trim.mode==2)
        db=trim.height*std::abs(pos[2])+trim.surround*std::min(1.,2*pos[1]);
    if (!o.noTrim) for(double& v:g) v*=std::pow(10.,db/20);
    return g;
}

void panWide(Gains& g,unsigned n,const ObjectProperties& o,const ObjectCommon& common,const ObjectTrim& t) {
    require(o.x>=0 && o.x<=1 && o.y>=0 && o.y<=1 && o.z>=-1 && o.z<=1 &&
            o.divergence>=0 && o.divergence<=1 && o.screen>=0 && o.screen<=1 &&
            common.screen>0 && common.screen<=1);
    const unsigned height=n==6?n:n==12?8:10;
    const double x=.5+(o.x-.5)*(1+o.screen*(common.screen-1));
    const double z=o.elevation && n>6?std::max(0.,o.z):0;
    double y=std::min(1.,o.y*(common.warp?2.:1.));
    y=std::clamp(y+std::lerp(t.listenerBalance,t.heightBalance,z),0.,1.);
    for (double w:o.width) require(w>=0 && w<=1);
    const double spread=std::max({o.width[0],o.width[1],o.width[2],o.divergence});
    double nearest=std::numeric_limits<double>::infinity();
    unsigned best=0;
    for (unsigned i=0;i<n;++i) {
        if (!allowed(i,n,o.zone) || (i>=height && !o.elevation)) continue;
        const double sx=i==2?.5:double(i%2);
        double sy=0;
        if (i>=height) sy=double((i-height)/2)/(n==16?2:1);
        else if (i>=8) sy=.25;
        else if (i>=6) sy=1;
        else if (i>=4) sy=n==6?1:.5;
        const double dz=z-(i>=height?1:0);
        const double r=(x-sx)*(x-sx)+(y-sy)*(y-sy)+dz*dz;
        if (r<nearest) {nearest=r;best=i;}
        g[i]=1/std::max(1e-12,r+.6*spread);
    }
    if (o.snap || (nearest==0 && !spread)) {
        g={};
        g[best]=1;
    } else {
        Gains ceiling{};
        for (unsigned i=height;i<n;++i) {ceiling[i]=g[i];g[i]=0;}
        double high=amplitude(ceiling)>0?z:0;
        normalize(g,std::sqrt(1-high));
        normalize(ceiling,std::sqrt(high));
        for (unsigned i=height;i<n;++i) g[i]=ceiling[i];
    }
}
}
Scene::Gains Scene::route(unsigned index,const ObjectProperties& o,const ObjectCommon& c) const {
    Gains g{};
    if (!o.active || o.gainDb==-std::numeric_limits<double>::infinity()) return g;
    require(o.gainDb>=-100 && o.gainDb<=24);
    auto& track=layout[index];
    auto id=track.anchor;
    const unsigned speaker=unsigned(id),side=speaker%2,height=n==16?10:8;
    const double half=std::sqrt(.5);
    auto t=trim && !o.noTrim?c.trim[*trim]:ObjectTrim{};
    if (t.mode!=2) t={};
    const auto lanes=renderOrder(n);
    const auto direct=std::find(lanes.begin(),lanes.end(),id);
    if (id==Anchor::Dynamic) {
        if (n==16) panWide(g,n,o,c,t);
        else g=spatial(n,o,c.trim[trim.value_or(n==6?1:8)],screen);
    }
    else if (id==Anchor::Isf) {
        require(isf && track.isf,Error::unsupported);
        auto row=isf->weights(*track.isf,track.ordinal,n==6?1:n==12?6:9);
        for (unsigned k=0;k<row.size();++k) {
            unsigned out=k<3?k:k+1;
            if (n==16 && k>=7) out=k>=11?k-3:k>=9?k+5:k+3;
            g[out]=row[k];
        }
    } else if (track.low()) g[3]=1;
    else if (n==6 && speaker>=4 && speaker<8) {
        bool rear=speaker>=6;
        for (auto& other:layout)
            if (other.anchor==Anchor::BackLeft || other.anchor==Anchor::BackRight) rear=true;
        g[4+side]=rear?half:1.;
    } else if (direct!=lanes.end()) g[size_t(direct-lanes.begin())]=1;
    else if (speaker<14) {
        if (n==6) g[4+side]=half;
        else g[height+side]=g[height+2+side]=half;
    } else {
        require(speaker<16);
        g[side]=half;
    }
    double gain=balance.main;
    if (id==Anchor::Dynamic && o.y<.5 && o.z<.5) {
        const double front=std::abs(2*o.x-1),f=(1-2*o.y)*(1-2*o.z);
        if (front<1) gain*=std::pow(balance.center,(1-front)*f);
        if (front>0) gain*=std::pow(balance.front,front*f);
    } else if (id==Anchor::Center) gain*=balance.center;
    else if (id==Anchor::Left || id==Anchor::Right) gain*=balance.front;
    for (unsigned i=0;i<n;++i) {
        double db=i==2?t.center:i>=height?t.height:i>=4?t.surround:0;
        g[i]*=gain*std::pow(10.,(o.gainDb+(n==16?db:0))/20.);
        require(std::abs(g[i])<=128);
    }
    return g;
}
std::vector<float> Scene::render(const ObjectAudio& a,ObjectBalance coefficients) {
    for (auto x:{coefficients.main,coefficients.center,coefficients.front}) require(x>=0 && x<=1);
    bool changed=balance!=coefficients;
    balance=coefficients;
    unsigned length=a.length;
    require(length && length<=8192 && !a.tracks.empty() && a.tracks.size()<=128 &&
            a.samples.size()==length*a.tracks.size() && a.metadata.blocks.size()<=7 &&
            clock<=std::numeric_limits<uint64_t>::max()-length-delay);
    const unsigned count=unsigned(a.tracks.size());
    auto& common=a.metadata.common;
    if (layout.empty()) {
        layout=a.tracks;
        current.resize(count);
        ObjectProperties initial;
        initial.gainDb=0;
        for (unsigned i=0;i<count;++i) {
            initial.active=layout[i].anchor!=Anchor::Dynamic;
            lastPosition.push_back(initial);
            current[i]=route(i,initial,common);
        }
        changed=false;
    }
    require(layout==a.tracks);
    if (changed && (a.metadata.blocks.empty() || a.metadata.blocks.front().time.sample)) {
        require(pending.size()<192);
        auto& next=pending.emplace_back(Key{clock+delay,0,{}});
        for (unsigned i=0;i<count;++i) next.gains.push_back(route(i,lastPosition[i],common));
    }
    for (const auto& block:a.metadata.blocks) {
        uint64_t at=clock+delay+block.time.sample;
        require(block.time.sample<length && block.time.ramp<=2048 && block.objects.size()==count &&
                pending.size()<192 && (pending.empty() || pending.back().sample<=at));
        Key event{at,block.time.ramp,{}};
        for (unsigned i=0;i<count;++i) event.gains.push_back(route(i,block.objects[i],common));
        pending.push_back(std::move(event));
        lastPosition=block.objects;
    }
    std::vector<float> out(length*n);
    for (unsigned k=0;k<length;++k,++clock) {
        while (!pending.empty() && pending.front().sample==clock) {
            phase=0;
            // TS 103 448 5.5.3 updates every speaker before the
            // first sample, with ramp_duration + 1 increments.
            const auto samples=pending.front().ramp;
            duration=fade==Fade::linearPower?std::max(1u,samples):samples+1;
            from=current;
            goal=std::move(pending.front().gains);
            pending.pop_front();
        }
        Gains sum{};
        for (unsigned i=0;i<count;++i) {
            auto& v=current[i];
            if (duration) {
                const double f=double(phase+1)/duration;
                for (unsigned j=0;j<n;++j) {
                    const auto a=from[i][j],b=goal[i][j];
                    // An ISF projection can be signed. Preserve polarity
                    // and take a continuous amplitude path across zero.
                    if (fade==Fade::linearPower && a*b>=0)
                        v[j]=std::copysign(std::sqrt(std::lerp(a*a,b*b,f)),a?a:b);
                    else v[j]=std::lerp(a,b,f);
                }
            }
            double value=a.samples[k*count+i];
            for (unsigned j=0;j<n;++j) sum[j]+=v[j]*value;
        }
        if (duration && ++phase==duration) {duration=0;current=goal;}
        for (unsigned j=0;j<n;++j) {
            out[k*n+j]=float(sum[j]);
            require(std::isfinite(out[k*n+j]));
        }
    }
    return out;
}
}
