#pragma once
#include "pcm.hpp"
#include "timeline.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cmath>
#include <cstring>

namespace ac4::cli {
// Bounded diagnostics on the external clock, independent of audio output.
inline void verify(Timeline& file) {
    auto times=file.length();
    auto width=file.channelCount();
    if (!times || !width || width>128) throw Error::malformed;
    constexpr unsigned span=4139;
    const unsigned size=unsigned(std::min<uint64_t>(times,span));
    const auto last=times-size;
    const std::array<uint64_t,3> starts={0,last/3,last};
    std::array<std::vector<float>,3> kept;
    double energy=0,peak=0;
    uint64_t lost=0;
    for (uint64_t start=0;start<times;) {
        auto chunk=file.prepare(start,65521);
        auto data=chunk.data();
        const auto n=std::min<uint64_t>(times-start,65521);
        if (data.size()!=n*width || chunk.width()!=width) throw Error::malformed;
        lost+=chunk.concealed();
        for (double x:data) {
            if (!std::isfinite(x)) throw Error::malformed;
            x*=pcmUnit;
            energy+=x*x;
            peak=std::max(peak,std::abs(x));
        }
        for (unsigned i=0;i<starts.size();++i) {
            auto lo=std::max(starts[i],start),hi=std::min(starts[i]+size,start+n);
            if (hi<=lo) continue;
            auto samples=data.subspan((lo-start)*width,(hi-lo)*width);
            kept[i].insert(kept[i].end(),samples.begin(),samples.end());
        }
        start+=n;
    }
    unsigned matched=0;
    for (unsigned i=0;i<starts.size();++i) {
        const bool end=i+1==starts.size();
        auto segment=file.prepare(starts[i],size+end);
        if (segment.data().size()!=size*width || kept[i].size()!=size*width ||
            std::memcmp(segment.data().data(),kept[i].data(),size*width*sizeof(float)))
            throw Error::malformed;
        matched+=size;
        if (end) {
            std::vector<float> dest((size+1)*width,1);
            if (segment.process(dest)!=size ||
                std::memcmp(dest.data(),kept[i].data(),size*width*sizeof(float)) ||
                !std::all_of(dest.end()-width,dest.end(),[](float v){return v==0;}))
                throw Error::malformed;
        }
    }
    if (!file.prepare(times,1).data().empty()) throw Error::malformed;
    std::printf("samples=%llu channels=%u hz=%u concealed=%llu checks=3 matched=%u peak=%.10g rms=%.10g\n",
                static_cast<unsigned long long>(times),width,file.sampleRate(),
                static_cast<unsigned long long>(lost),matched,peak,std::sqrt(energy/(times*width)));
}
}
