#include "prediction.hpp"
#include "check.hpp"
#include "extend.hpp"
#include <fstream>
#include <numbers>
#include <cmath>
using namespace test;
namespace {
AspxTables plan() {
    std::ifstream f(".build/aspx",std::ios::binary);
    Data tables(std::istreambuf_iterator<char>(f),{});
    return AspxTables(tables);
}
AspxFrame flat(const AspxTables& p) {
    AspxFrame f;
    f.grid.slots=16;
    f.grid.stride=1;
    auto& row=p.templates[0];
    f.grid.master.assign(row.begin()+10,row.begin()+17);
    f.grid.high.assign(row.begin()+11,row.begin()+17);
    f.grid.low={row[11],row[12],row[14],row[16]};
    f.grid.noise={row[11],row[16]};
    auto& c=f.ch[0];
    Envelope e;
    e.first=0; e.last=16;
    e.high=true;
    e.value.fill(100.);
    c.signal={e};
    e.value.fill(3.);
    c.noise={e};
    return f;
}
}
TEST(extend_flat_tone_and_masks) {
    const auto p=plan();
    auto f=flat(p);
    auto& c=f.ch[0];
    c.frequency[0]=true;
    c.frequency[1]=true;
    c.harmonic[1]=true;
    c.time[12]=true;
    ExtensionConfig cfg;
    cfg.interpolate=true;
    AspxSynthesis synth;
    double error=0;
    for (unsigned frame=0;frame<2;++frame) {
        QmfFrame q{};
        for (auto& slot:q) {
            for (unsigned j=0;j<20;++j) slot[j]={double(j-0u),0.};
            for (unsigned j=22;j<32;++j) slot[j]={-1.,3.};
        }
        auto input=q;
        synth.prepare(q,16);
        synth.render(p,cfg,f.grid,c,48000,q);
        for (unsigned t=0;t<16;++t) for (unsigned k=22;k<32;++k) {
            const auto time=16*frame+t;
            const auto wave=time<3 ? std::complex<double>{} : input[t][k];
            const double source=time<3?0:k-12;
            double power=(k-12)*(k-12)*(frame?1.:13./16.);
            const bool inToneBand=k==24 || k==25;
            auto patch=source*std::sqrt((inToneBand?75.:25.)/(1.+power));
            auto noise=std::sqrt(75.)*p.noise[(10*time+k-21)%512];
            auto tone=k==25?std::polar(5.,-std::numbers::pi*(time+1)*.5):std::complex<double>{};
            auto result=patch+(k==25?std::complex<double>{}:noise)+tone;
            if (k<24) result+=wave;
            if (t==12) result=wave;
            error=std::max(error,std::abs(q[t][k]-result));
        }
    }
    std::printf("A-SPX tone, patch, noise and mask peak error %.9g\n",error);
    CHECK(error<1e-10);
}
TEST(extend_silence_limiter_and_grid_validation) {
    const auto p=plan();
    auto f=flat(p);
    ExtensionConfig cfg;
    cfg.limit=true; cfg.preflat=true;
    auto& c=f.ch[0];
    c.tna[0]=3;
    AspxSynthesis synth;
    QmfFrame q{};
    synth.prepare(q,16);
    synth.render(p,cfg,f.grid,c,44100,q);
    for (unsigned t=0;t<16;++t) for (unsigned k=22;k<32;++k)
        CHECK(std::abs(q[t][k]-10.*p.noise[(t*10+k-21)%512])<1e-10);
    for (unsigned i=0;i<5;++i) {
        auto bad=f;
        if (i==0) bad.grid.high.back()=65;
        if (i==1) bad.grid.low.clear();
        if (i==2) bad.ch[0].signal[0].last=20;
        if (i==3) bad.ch[0].noise.clear();
        if (i==4) bad.ch[0].tna[0]=4;
        rejects([&]{
            synth.prepare(q,16);
            synth.render(p,cfg,bad.grid,bad.ch[0],48000,q);
        });
    }
}
TEST(time_mask_crossing_variable_border) {
    const auto p=plan();
    for (unsigned stride:{1,2}) for (unsigned extra:{1,2,3}) {
        auto f=flat(p);
        f.grid.stride=stride;
        auto& c=f.ch[0];
        ExtensionConfig cfg;
        AspxSynthesis synth;
        unsigned slots=16*stride;
        for (unsigned frame=0;frame<2;++frame) {
            for (auto* e:{&c.signal[0],&c.noise[0]}) {
                e->first=frame?extra:0;
                e->last=frame?16:16+extra;
                e->value.fill(0.);
            }
            c.time.fill(false);
            c.time[frame?0:1]=true;
            c.frequency[1]=true;
            QmfFrame q{};
            for (unsigned j=0;j<slots;++j)
                for (unsigned b=22;b<26;++b) q[j][b]={double(1+frame*slots+j),double(b)};
            synth.prepare(q,slots);
            synth.render(p,cfg,f.grid,c,48000,q);
            if (frame) for (unsigned j=0;j<slots;++j) for (unsigned k=22;k<26;++k) {
                // The input waveform has uniform delay. For 22 and 23 there
                // is no tone, noise, frequency mask or replicated energy.
                std::complex<double> expected{};
                if (j<stride || k>=24) expected={double(slots+j+1-3*stride),double(k)};
                CHECK(q[j][k]==expected);
            }
        }
    }
}

TEST(aspx_predict_and_preflatten) {
    using Z=std::complex<double>;
    const auto p=plan();
    auto f=flat(p);
    auto& ch=f.ch[0];
    ch.noise[0].value.fill(0.);
    ch.time[7]=true;
    ch.frequency.fill(true);
    // The dB envelope is exactly cubic, so its projection is known
    // without fitting. Compensate the initial three quiet slots.
    auto db=[](unsigned k) {
        const double u=k-10.5;
        return 9.+.014*u*u+.002*u*u*u;
    };
    double mean=0;
    for (unsigned k=0;k<22;++k) mean+=db(k)/22;
    auto signal=[&](int t,unsigned k)->Z {
        if (t<0) return {};
        if (k>=22) {
            if (!(k%2) || t%3) return {};
            return {double(t)/20,-.0625*k};
        }
        double power=(std::pow(10.,db(k)/10)-1)*(t<13?16./13:1.);
        return std::polar(std::sqrt(power),.048*t*t+.071*t*k);
    };
    double error=0;
    for (bool slope:{false,true}) for (bool prediction:{false,true}) {
        ExtensionConfig cfg;
        cfg.interpolate=true;
        cfg.preflat=slope;
        AspxSynthesis synth;
        double chirp=0;
        unsigned previous=0;
        for (int frame=0;frame<3;++frame) {
            ch.tna[0]=prediction?unsigned(2-frame):0;
            const double target=p.chirp[previous][ch.tna[0]];
            previous=ch.tna[0];
            chirp+=(target-chirp)*(target<chirp?.75:29./32);
            if (chirp<1./64) chirp=0;
            QmfFrame q{};
            for (int t=0;t<16;++t) for (unsigned k=0;k<32;++k)
                q[t][k]=signal(frame*16+t,k);
            synth.prepare(q,16);
            synth.render(p,cfg,f.grid,ch,48000,q);
            for (unsigned k=22;k<32;++k) {
                const unsigned lo=k-12;
                auto at=[&](int t){return signal(frame*16+t-3,lo);};
                // Correlate the even samples directly on the uncut
                // signal, including both lagged samples from history.
                auto covariance=[&](int i,int j) {
                    Z v{};
                    for (int t=0;t<=18;t+=2) v+=at(t-2*i)*std::conj(at(t-2*j));
                    return v;
                };
                const auto a=covariance(0,1),b=covariance(0,2),cross=covariance(1,2);
                const auto v=covariance(1,1).real(),w=covariance(2,2).real();
                auto second=(a/v*cross-b)/(w-std::norm(cross)/v/(1.+std::ldexp(1.,-20)));
#ifdef VAC4_TEST_PRINTED_ALPHA0
                auto first=(second*std::conj(cross)-a)/v;
#else
                auto first=-(a+second*std::conj(cross))/v;
#endif
                if (std::max(std::abs(first),std::abs(second))>=4.) first=second=Z{};
                double energy=0;
                std::array<Z,16> y;
                for (int t=0;t<16;++t) {
                    y[t]=at(t)+chirp*first*at(t-2)+chirp*chirp*second*at(t-4);
                    if (slope) y[t]*=std::pow(10.,(mean-db(lo))/20);
                    energy+=std::norm(y[t])/16;
                }
                for (int t=0;t<16;++t) {
                    auto expected=signal(frame*16+t-3,k);
                    if (t!=7) expected+=10.*y[t]/std::sqrt(1.+energy);
                    error=std::max(error,std::abs(expected-q[t][k]));
                }
            }
        }
    }
    std::printf("A-SPX prediction, cubic envelope and sparse waveform peak error %.9g\n",error);
    CHECK(error<1e-10);
}

TEST(aspx_mean_power_per_qmf_sample) {
    const auto p=plan();
    // I 5.7.6.4.2.1. Repeating each complex sample cannot change
    // its mean-square value. Magnitude 5 gives 25 in every cell.
    // Pseudocode 95 then gives sqrt(104/(1+25)) = 2.
    for (unsigned stride:{1,2}) for (bool interpolate:{false,true}) {
        auto f=flat(p);
        f.grid.stride=stride;
        f.ch[0].signal[0].value.fill(104.);
        f.ch[0].noise[0].value.fill(0.);
        ExtensionConfig cfg;
        cfg.interpolate=interpolate;
        AspxSynthesis bank;
        for (unsigned frame=0;frame<2;++frame) {
            QmfFrame q{};
            for (auto& t:q) for (unsigned k=0;k<20;++k) t[k]={3.,4.};
            bank.prepare(q,16*stride);
            bank.render(p,cfg,f.grid,f.ch[0],48000,q);
            if (frame) for (unsigned t=0;t<16*stride;++t)
                for (unsigned k=22;k<32;++k)
                    CHECK(std::abs(q[t][k]-std::complex<double>(6.,8.))<1e-12);
        }
    }
}

TEST(aspx_prediction_residual_energy) {
    using Z=std::complex<double>;
    // Deliberately correlated regressors with nonzero imaginary cross term.
    const Z x[]={{1,1},{2,-1},{-.5,2},{-2,-1},{.25,-1},{2,1},{-.75,.5},{1,-1}};
    const auto taps=ac4::detail::predict([&](int j){return x[j/2];},12);
    auto energy=[&](Z a,Z b){
        double e=0;
        for(int t=2;t<8;++t) e+=std::norm(x[t]+a*x[t-1]+b*x[t-2]);
        return e;
    };
    // Minimize the measured real quadratic by coordinate descent. Recover
    // each parabola from three energies, without forming any covariances.
    Z a{},b{};
    for(int step=0;step<80;++step)
        for(auto tap:{&a,&b}) for(auto axis:{Z{1,0},Z{0,1}}) {
            const double zero=energy(a,b);
            *tap+=axis;
            const double plus=energy(a,b);
            *tap-=2.*axis;
            const double minus=energy(a,b);
            *tap+=axis*(1.+.5*(minus-plus)/(plus+minus-2.*zero));
        }
    const double actual=energy(taps.a,taps.b),minimum=energy(a,b);
    std::printf("Signal %.12g, residual %.12g, measured minimum %.12g\n",
                energy({},{}),actual,minimum);
    CHECK(minimum<.95*energy({},{}));
#ifdef VAC4_TEST_PRINTED_ALPHA0
    CHECK(actual>minimum*1.001);
#else
    // The prescribed regularization perturbs the second tap slightly.
    CHECK(std::abs(actual-minimum)<1e-10*minimum);
    for(auto d:{Z{.001,0},Z{0,.001}}) for(double sign:{-1.,1.}) {
        CHECK(actual<energy(taps.a+d*sign,taps.b));
        CHECK(actual<energy(taps.a,taps.b+d*sign));
    }
#endif
}

TEST(aspx_attack_energy_and_carry) {
    const auto p=plan();
    auto f=flat(p);
    auto& ch=f.ch[0];
    ExtensionConfig cfg;
    cfg.interpolate=true;
    AspxSynthesis synth;
    // No low-band energy. A 3:1 noise ratio on 100 power supplies 75
    // noise power except in the attack envelope. Keep the noise clock.
    for(unsigned frame=0;frame<4;++frame) {
        ch.pointer=frame==0?0:frame==1?1:-1;
        QmfFrame q{};
        synth.prepare(q,16);
        synth.render(p,cfg,f.grid,ch,48000,q);
        for (unsigned t=0;t<16;++t) for(unsigned k=22;k<32;++k) {
            auto expected=std::sqrt(75.)*p.noise[(10*(16*frame+t)+k-21)%512];
            if(frame==0 || frame==2) expected={};
            CHECK(std::abs(q[t][k]-expected)<1e-10);
        }
    }
}

TEST(aspx_processed_overlap_for_prediction) {
    auto p=plan();
    auto f=flat(p);
    auto& c=f.ch[0];
    ExtensionConfig cfg;
    cfg.interpolate=true;
    AspxSynthesis synth;
    QmfFrame q{};
    for (unsigned i=0;i<16;++i) q[i][12]=double(i+1);
    auto current=synth.prepare(q,16);
    // I 5.7.5.2 covers the first two slots of the next frame. Model
    // an exact gain of two. The third slot still belongs to the next
    // envelope. The predictor sees one continuous processed sequence.
    c.signal[0].last=c.noise[0].last=18;
    current[16][12]*=2.;
    current[17][12]*=2.;
    synth.render(p,cfg,f.grid,c,48000,q);
    for (unsigned i=0;i<16;++i) q[i][12]=double(i+17);
    c.signal[0].first=c.noise[0].first=2;
    c.signal[0].last=c.noise[0].last=16;
    c.tna[0]=2;
    synth.prepare(q,16);
    synth.render(p,cfg,f.grid,c,48000,q);
    auto x=[](int t){return double(t+14)*(t==0 || t==1?2:1);};
    double xx=0,zz=0,xz=0,yx=0,yz=0;
    for (int t=0;t<=18;t+=2) {
        xx+=x(t-2)*x(t-2); zz+=x(t-4)*x(t-4);
        xz+=x(t-2)*x(t-4); yx+=x(t)*x(t-2); yz+=x(t)*x(t-4);
    }
    const double b=(yx*xz-yz*xx)/(xx*zz-xz*xz/(1.+0x1p-20));
#ifdef VAC4_TEST_PRINTED_ALPHA0
    const double a=(b*xz-yx)/xx;
#else
    const double a=-(b*xz+yx)/xx;
#endif
    CHECK(std::abs(a)<4 && std::abs(b)<4);
    const double chirp=.9*29/32;
    auto patch=[&](int t){return x(t)+a*chirp*x(t-2)+b*chirp*chirp*x(t-4);};
    double power=0;
    for(int t=2;t<16;++t) power+=patch(t)*patch(t)/14;
    const auto expected=patch(2)*5./std::sqrt(1.+power)+std::sqrt(75.)*p.noise[183];
    CHECK(std::abs(q[2][24]-expected)<1e-10);
}
