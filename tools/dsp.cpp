// Offline kernel measurements and binary comparison stream. See docs/dsp.md.
#include "qmf.hpp"
#include "synthesis.hpp"
#include <algorithm>
#include <bit>
#include <ctime>
#include <cstdio>
#include <stdexcept>
#include <string_view>

namespace {
using namespace ac4;
using Signal=std::vector<double>;

// Deterministic, non-periodic input over the short measurement interval.
// The filter prototype is intentionally synthetic. No external data needed.
double sample() {
    static uint32_t state=42;
    state=1664525u*state+1013904223u;
    return double(state)/2147483648.-1;
}
QmfPlan filter() {
    std::vector<uint8_t> bytes;
    for (unsigned i=0;i<640;++i) {
        auto bits=std::bit_cast<uint64_t>(sample());
        for (unsigned j=8;j;--j) bytes.push_back(uint8_t(bits>>(8*(j-1))));
    }
    return QmfPlan(bytes);
}

void check(bool ok) {
    if (!ok) throw std::runtime_error("DSP operation failed");
}
template<class T> void write(std::span<T> values) {
    check(std::fwrite(values.data(),sizeof(T),values.size(),stdout)==values.size());
}
void compare() {
    for (unsigned hz:{44100,48000,96000,192000}) {
        for (unsigned base:{1536,1920,2048}) {
            if (hz==44100 && base!=2048) continue;
            const unsigned full=base*(hz==44100?1:hz/48000);
            Synthesis bank(full,hz);
            // Each long/short transition and its reverse, with signed zeroes.
            for (unsigned i=0;i<5;++i) for (unsigned j=0;j<5;++j) {
                for (unsigned n:{full>>i,full>>j}) {
                    Signal x(n),y(n);
                    if (i!=j) std::generate(x.begin(),x.end(),sample);
                    else x.back()=-0.;
                    check(bank.process(x,y));
                    write(std::span(y));
                }
            }
        }
    }
    const auto plan=filter();
    QmfBank bank;
    for (unsigned t=0;t<512;++t) {
        std::array<double,64> x,y;
        std::generate(x.begin(),x.end(),sample);
        if (t%29<12) x.fill(0);
        QmfSlot slot;
        bank.analyze(plan,x,slot);
        write(std::span(slot.data(),slot.size()));
        bank.synthesize(plan,slot,y);
        write(std::span(y.data(),y.size()));
    }
    for (unsigned n:{384,512,768,960,1024,1536,1920,2048}) {
        AlignedQmf aligned(n);
        Signal x(n);
        for (unsigned t=0;t<11;++t) {
            std::generate(x.begin(),x.end(),sample);
            check(aligned.process(plan,x,x));
            write(std::span(x));
        }
    }
    check(std::fflush(stdout)==0);
}

template<class F> void measure(const char* name,unsigned length,F run) {
    constexpr unsigned blocks=9;
    std::array<double,blocks> ns;
    const unsigned repetitions=(1u<<18)/length;
    double total=0;
    for (auto& time:ns) {
        const auto start=std::clock();
        for (unsigned j=0;j<repetitions;++j) total+=run();
        const auto elapsed=std::clock()-start;
        time=1e9*double(elapsed)/CLOCKS_PER_SEC/(length*repetitions);
    }
    std::sort(ns.begin(),ns.end());
    std::printf("%s\t%u\t%.3f\t%a\n",name,length,ns[blocks/2],total);
}

void benchmark() {
    std::puts("stage\tlength\tmedian_ns_per_sample\tguard_sum");
    const auto plan=filter();
    for (unsigned n:{384,1536,1920,2048}) {
        Signal x(n),y(n);
        std::generate(x.begin(),x.end(),sample);
        Synthesis imdct(n,48000);
        AlignedQmf bank(n);
        measure("IMDCT",n,[&]{check(imdct.process(x,y)); return y[n/2];});
        measure("QMF",n,[&]{check(bank.process(plan,x,y)); return y[n/2];});
        measure("both",n,[&]{
            check(imdct.process(x,y));
            check(bank.process(plan,y,y));
            return y[n/2];
        });
    }
}
}

int main(int argc,char** argv) try {
    if (argc==1) benchmark();
    else if (argc==2 && std::string_view(argv[1])=="--binary") compare();
    else {
        std::fprintf(stderr,"usage: dsp [--binary]\n");
        return 2;
    }
    return 0;
} catch (...) {return 1;}
