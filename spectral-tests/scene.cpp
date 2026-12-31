#include <algorithm>
#include "check.hpp"
#include "scene.hpp"
#include <cmath>
#include <fstream>
#include <numeric>
using namespace test;
namespace {
ObjectAudio point(unsigned n,Anchor a=Anchor::Dynamic) {
    ObjectTrack t;
    t.anchor=a;
    ObjectAudio audio{{t},std::vector<float>(n,1),n,{}};
    ObjectProperties o;
    o.gainDb=0;o.active=true;o.elevation=true;o.y=0;o.x=0;
    audio.metadata.blocks.push_back({{0,0},{o}});
    return audio;
}
double power(std::span<const float> line) {
    return std::inner_product(line.begin(),line.end(),line.begin(),0.);
}
}
TEST(scene_pan_motion) {
    for (unsigned n:{6,12,16}) {
        Scene output(n,{},2);
        auto a=point(12);
        auto block=a.metadata.blocks[0];
        block.time={4,4};block.objects[0].x=1;
        a.metadata.blocks.push_back(block);
        auto pcm=output.render(a);
        CHECK(pcm.size()==12*n && pcm[2*n]==1 && pcm[10*n+1]==1);
        CHECK(pcm[n-1]==0 && pcm[n]==0);
        for (unsigned i=2;i<12;++i) {
            auto row=std::span(pcm).subspan(i*n,n);
            double t=i<6?0:std::min(1.,(i-5)/5.);
            CHECK(std::abs(power(row)-(1-t)*(1-t)-t*t)<1e-5 && row[3]==0);
        }
        CHECK(std::abs(pcm[8*n+1]-.6)<1e-5);
        a.metadata.blocks.clear();
        pcm=output.render(a);
        CHECK(pcm[1]==1);
        block.time={0,0};block.objects[0].active=false;
        a.metadata.blocks.push_back(block);
        pcm=output.render(a);
        CHECK(pcm[n+1]==1 && power(std::span(pcm).subspan(2*n))==0);
        for (unsigned zone=0;zone<=6;++zone) {
            auto x=point(1);
            x.metadata.common.trim[1].mode=1;
            auto& p=x.metadata.blocks[0].objects[0];
            p.x=.34;p.y=.72;p.z=.6;p.zone=zone;p.gainDb=-6;
            p.width.fill(.34);p.divergence=.3;
            auto z=Scene(n).render(x);
            CHECK(std::abs(power(z)-std::pow(10.,-.6))<1e-5 && !z[3]);
            if (zone==4) CHECK(z[2] && !z[4]);
            if (zone==5) CHECK(!z[0] && !z[2]);
            p.snap=true;
            z=Scene(n).render(x);
            CHECK(std::abs(power(z)-std::pow(10.,-.6))<1e-5 && !z[3]);
        }
    }
}
TEST(scene_static_speakers) {
    for (unsigned n:{6,12,16}) {
        for (unsigned i=0;i<17;++i) {
            auto a=point(2,Anchor(i));
            auto pcm=Scene(n).render(a);
            if (i==3 || i==16) CHECK(pcm[3]==1);
            else CHECK(!pcm[3]);
            CHECK(power(pcm)>0);
        }
        auto a=point(2,Anchor::Center);
        auto& t=a.metadata.common.trim[3];
        t.mode=2;t.center=-6;
        CHECK(std::abs(Scene(n,{},0,3).render(a)[2]-(n==16?std::pow(10.,-.3):1.))<1e-6);
        CHECK(Scene(n).render(a)[2]==1);
    }
    auto a=point(1);
    a.metadata.blocks[0].time.sample=1;
    rejects([&]{Scene(6).render(a);});
    rejects([&]{Scene(8);});
}
TEST(isf_matrices) {
    std::ifstream f(".build/isf",std::ios::binary);
    Data pack(std::istreambuf_iterator<char>(f),{});
    std::ifstream expected(".build/isf-test");
    unsigned system,layout,count,width;
    unsigned cases=0;
    IsfPlan matrices(pack);
    while (expected>>system>>layout>>count>>width) {
        std::vector<double> sum(width);
        for (unsigned i=0;i<count;++i) {
            auto row=matrices.weights(system,i,layout);
            CHECK(row.size()==width);
            for (unsigned j=0;j<width;++j) sum[j]+=(double(i)-4)*row[j];
        }
        for (unsigned j=0;j<width;++j) {
            double y{};
            CHECK(expected>>y);
            CHECK(std::abs(sum[j]-y)<1e-7);
        }
        ++cases;
    }
    CHECK(cases==60);
    for (unsigned n:{6,12,16}) {
        auto a=point(8,Anchor::Isf);
        a.tracks[0].isf=0;
        auto pcm=Scene(n,pack).render(a);
        CHECK(power(pcm)>0 && pcm[3]==0 && pcm[0]==pcm[1]);
    }
    for (size_t k=0;k<pack.size();k+=11) rejects([&]{IsfPlan p(Bytes(pack).first(k));});
    std::fill(pack.begin(),pack.end(),255);
    rejects([&]{IsfPlan p(pack);});
}
TEST(scene_elevation_power) {
    for (unsigned n:{12,16}) for (int h=0;h<=4;++h) {
        auto x=point(1);
        auto& p=x.metadata.blocks[0].objects[0];
        p.x=.25;p.y=.37;p.z=h*.25;
        auto y=Scene(n).render(x);
        double expected=n==12?std::pow(std::sin(p.z*std::acos(-1.)/2),2):p.z;
        CHECK(std::abs(power(std::span(y).subspan(n==12?8:10))-expected)<1e-5);
    }
}

TEST(rendered_speaker_identity_and_update_time) {
    // Part II table A.27 identities. Packing is local to the renderer.
    using enum Anchor;
    CHECK(renderOrder(8).empty());
    for (unsigned n:{6,12,16}) {
        const auto names=renderOrder(n);
        CHECK(names.size()==n && names[2]==Center && names[3]==Lfe);
        CHECK(names[4]==SideLeft && names[5]==SideRight);
        if (n>6) CHECK(names[6]==BackLeft && names[n-1]==TopBackRight);
        if (n==16) CHECK(names[8]==WideLeft && names[12]==TopSideLeft);
        for (unsigned i=0;i<n;++i) {
            auto audio=point(1,names[i]);
            const auto out=Scene(n).render(audio);
            CHECK(out[i]==1 && power(out)==1);
        }
        if (n==6) continue;
        // A centre-to-corner update crosses the frame boundary.
        Scene scene(n,{},2048);
        auto audio=point(2048);
        auto& first=audio.metadata.blocks[0];
        first.objects[0].x=.5;
        auto change=first;
        change.time={1024,1024};
        auto& target=change.objects[0];
        target.x=target.y=target.z=1;
        for (unsigned frame=0;frame<8;++frame) {
            if (frame==6) audio.metadata.blocks.push_back(change);
            const auto out=scene.render(audio);
            for (unsigned k=0;k<2048;++k) {
                const unsigned t=frame*2048+k;
                const auto ramp=std::clamp((double(t)-15360+1)/1025.,0.,1.);
                CHECK(std::abs(out[k*n+n-1]-ramp)<1e-6);
                if(t>=2048) CHECK(std::abs(out[k*n+2]-(1-ramp))<1e-6);
            }
            audio.metadata.blocks.clear();
        }
    }
}

TEST(renderer_axes_screen_and_divergence) {
    auto a=point(1);
    auto& o=a.metadata.blocks[0].objects[0];
    o.x=.25;
    auto v=Scene(12).render(a);
    CHECK(std::abs(v[0]-std::sqrt(.5))<1e-6 && v[2]==v[0] && !v[1]);
    o.x=.5;o.divergence=1;
    v=Scene(12).render(a);
    CHECK(std::abs(v[0]-std::sqrt(.5))<1e-6 && v[0]==v[1] && !v[2]);
    o.z=1;o.divergence=0;o.x=.375;
    v=Scene(12).render(a);
    CHECK(std::abs(v[8]-std::cos(std::acos(-1.)/8))<1e-6);
    CHECK(std::abs(v[9]-std::sin(std::acos(-1.)/8))<1e-6);
    o.x=.5;o.y=.5;o.z=.5;o.width.fill(.5);
    v=Scene(12).render(a);
    CHECK(std::abs(power(v)-1.)<1e-6 && v[8]==v[9] && v[10]==v[11] && !v[3]);
    o.width.fill(0);o.y=0;o.z=0;o.x=0;o.screen=1;
    a.metadata.common.screen=.5;
    v=Scene(12).render(a);
    CHECK(v[0]==1 && !v[2]);
}
TEST(renderer_ramp_retargets_current_gain) {
    auto a=point(6);
    auto b=a.metadata.blocks[0];
    b.time={1,3};b.objects[0].x=1;
    a.metadata.blocks.push_back(b);
    b.time={3,1};b.objects[0].active=false;
    a.metadata.blocks.push_back(b);
    auto y=Scene(12).render(a);
    CHECK(y[12]==.75 && y[13]==.25 && y[24]==.5 && y[25]==.5);
    CHECK(y[36]==.25 && y[37]==.25 && !y[48] && !y[49]);
}
TEST(renderer_trim_and_speaker_anchors) {
    auto a=point(1);
    auto& o=a.metadata.blocks[0].objects[0];
    o.y=1;
    CHECK(std::abs(Scene(6).render(a)[4]-std::pow(10.,-.15))<1e-6);
    auto& t=a.metadata.common.trim[1];
    t.mode=2;t.surround=-6;
    CHECK(std::abs(Scene(6).render(a)[4]-std::pow(10.,-.3))<1e-6);
    o.noTrim=true;
    CHECK(Scene(6).render(a)[4]==1);
    CHECK(std::abs(Scene(6).render(point(1,Anchor::BackLeft))[4]-std::sqrt(.5))<1e-6);
    auto m=Scene(12).render(point(1,Anchor::TopSideRight));
    CHECK(std::abs(m[9]-std::sqrt(.5))<1e-6 && m[9]==m[11]);
}

TEST(renderer_target_screen_and_snap) {
    auto a=point(1);
    auto& o=a.metadata.blocks[0].objects[0];
    o.screen=1;
    auto v=Scene(12,{},0,{},Screen{.5,0,.5,1}).render(a);
    CHECK(v[0]==v[2] && std::abs(v[0]-std::sqrt(.5))<1e-6);
    o.screen=0;o.snap=true;o.x=.48;o.y=.05;o.z=.08;
    o.width.fill(.6);o.divergence=.4;
    v=Scene(12).render(a);
    CHECK(v[2]==1 && power(v)==1);
    rejects([&]{Scene(6,{},0,{},Screen{.5,0,-1,1});});
}

TEST(power_interpolates_squared_gain_and_honors_duration) {
    auto a=point(9);
    auto move=a.metadata.blocks[0];
    move.time={1,4};
    move.objects[0].x=1;
    a.metadata.blocks.push_back(move);
    move.time={5,2};
    move.objects[0].active=false;
    a.metadata.blocks.push_back(move);
    auto y=Scene(12,{},0,{}, {},Fade::linearPower).render(a);
    for (unsigned i=0;i<=4;++i) {
        CHECK(std::abs(y[12*i]-std::sqrt(1.-i/4.))<1e-6);
        CHECK(std::abs(y[12*i+1]-std::sqrt(i/4.))<1e-6);
    }
    CHECK(std::abs(y[61]-std::sqrt(.5))<1e-6 && y[73]==0);
}
