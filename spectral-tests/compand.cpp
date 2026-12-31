#include "check.hpp"
#include "extension_chain.hpp"
#include <fstream>
#include "compand.hpp"
#include <cmath>
using namespace test;
TEST(compand_gain_modes) {
    // Means 1/8192 and 1 give gains 1/128 and 1. The mean includes
    // a silent slot so averaging gains differs from averaging levels.
    std::array<QmfFrame,2> q;
    const std::array<unsigned,2> stop{8,12};
    for (unsigned flags=0;flags<8;++flags) {
        CompandControl ctl;
        ctl.count=2;
        ctl.sync=flags&1;
        ctl.average=flags&2;
        ctl.enabled[0]=flags&4;
        ctl.enabled[1]=ctl.sync ? ctl.enabled[0] : !ctl.enabled[0];
        for (auto& frame:q) for (auto& slot:frame) slot.fill({1.,-2.});
        for (unsigned c=0;c<2;++c) {
            for (unsigned k=2;k<stop[c];++k) {
                const double amp=(c?32768.:4.)/.9105;
                q[c][2][k]={.8*amp,-.4*amp};
                q[c][3][k]={0,0};
            }
        }
        auto original=q;
        CHECK(compand(q,ctl,2,stop,2,4));
        for (unsigned c=0;c<2;++c) {
            const double g=c?1.:1./128;
            double gain=1;
            if (ctl.sync) {
                if (ctl.enabled[0]) gain=(129./256)*std::exp2(20./13);
                else if (ctl.average) gain=(129./512)*std::exp2(20./13);
            } else {
                if (ctl.enabled[c]) gain=g*std::exp2(20./13);
                else if (ctl.average) gain=g*2;
            }
            for (unsigned i=0;i<32;++i) for (unsigned k=0;k<64;++k) {
                const auto expected=original[c][i][k]*((i==2 && k>=2 && k<stop[c])?gain:1.);
                CHECK(std::abs(q[c][i][k]-expected)<1e-8);
            }
        }
        CHECK(!compand(q,ctl,2,stop,0,33));
        CHECK(!compand(q,ctl,8,stop,0,1));
        CHECK(!compand(q,ctl,0,std::array<unsigned,2>{1,65},2,4));
        CHECK(!compand(q,ctl,0,stop,2,2));
    }
}
TEST(synchronized_variable_windows) {
    std::ifstream plan(".build/aspx",std::ios::binary);
    Data books(std::istreambuf_iterator<char>(plan),{});
    std::ifstream packets(".build/aspx-staggered",std::ios::binary);
    Spectra s;
    s.config.mode=s.config.codec=1;
    s.config.start=5;s.config.stop=2;s.config.noiseGroups=3;
    s.config.moreEnvelopes=true;s.config.resolution=3;
    s.channels=s.compand.count=2;
    s.compand.sync=true;
    for (unsigned n:{384,512,768,960,1024,1536,1920,2048})
        for (unsigned extended:{1,0}) for (unsigned offset:{1,2,3}) {
            std::array<ExtensionChain,2> tests{ExtensionChain(books),ExtensionChain(books)};
            unsigned slots=n/64,stride=slots>16?2:1,over=offset*stride;
            for (unsigned frame=0;frame<2;++frame) {
                uint16_t length;
                CHECK(packets.read(reinterpret_cast<char*>(&length),2) && length<1024);
                Data data((length+7)/8);
                CHECK(packets.read(reinterpret_cast<char*>(data.data()),data.size()));
                for (unsigned avg:{0,1}) {
                    auto& chain=tests[avg];
                    s.compand.enabled.fill(!avg);
                    s.compand.average=avg;
                    CHECK(chain.readExtension(data,s,n,!frame)==length);
                    std::vector<QmfFrame> signal(2);
                    for (unsigned c=0;c<2;++c) for (auto& t:signal[c])
                        for (unsigned b=0;b<22;++b) t[b]=(c?32768.:4.)/.9105;
                    chain.apply(n,48000,0,signal);
                    for (unsigned c=0;c<2;++c) for (unsigned j=0;j<slots;++j) {
                        double mean=(129./256);
                        if (avg && (!frame || (extended==c && j<over)))
                            mean*=1.-3.*stride/(slots+over);
                        double value=(!frame && j<3*stride)?0.:mean*std::exp2(20./13)*(c?32768.:4.)/.9105;
                        for (unsigned k=0;k<22;++k) CHECK(std::abs(signal[c][j][k]-value)<1e-8);
                    }
                }
            }
        }
}

TEST(synchronized_intervals_checked_before_write) {
    std::array<QmfFrame,2> frames{};
    for (auto& row:frames) for (auto& slot:row) slot.fill(1.);
    const auto saved=frames;
    CompandControl ctl;
    ctl.count=2;
    ctl.sync=ctl.enabled[0]=true;
    std::array<std::span<QmfSlot>,2> input{frames[0],frames[1]};
    using Bounds=std::array<unsigned,2>;
    const Bounds stop{16,22};
    CHECK(!synchronizedCompand(input,ctl,0,stop,Bounds{1,0},Bounds{3,33}));
    CHECK(!synchronizedCompand(input,ctl,0,stop,Bounds{1,0},Bounds{2,0}));
    CHECK(!synchronizedCompand(input,ctl,0,stop,Bounds{0,5},Bounds{3,7}));
    CHECK(!synchronizedCompand(input,ctl,0,stop,{},Bounds{2,4}));
    CHECK(frames==saved);
}

TEST(compand_detector_full_scale) {
    // For one real bin the mean is 0.9105 times its modulus. In full
    // scale units let the mean be 1/2. The gain is exactly 2, since
    // 20/13 - 7/13 = 1. At 1/16384 it is exactly 1/64.
    CompandControl ctl;
    ctl.count=1;
    ctl.enabled[0]=true;
    std::array<QmfFrame,1> input{};
    input[0][0][1]=16384./.9105;
    input[0][1][1]=-2./.9105;
    input[0][1][2]=77.;
    CHECK(compand(input,ctl,1,std::array<unsigned,1>{2},0,2));
    CHECK(std::abs(input[0][0][1].real()*.9105-32768)<1e-9);
    CHECK(std::abs(input[0][1][1].real()*.9105+1./32)<1e-14);
    CHECK(input[0][1][2].real()==77.);
}
