#pragma once
#include "bits.hpp"
#include <algorithm>
#include <array>

namespace ac4::detail {
// A granule uses one 30-bit lookahead. Only commit its actual encoded
// length to the caller. The following syntax can start inside the lookahead.
class Arithmetic {
    static constexpr unsigned unit=32768, half=1u<<29;
    Bits& source;
    Bits look;
    unsigned width=half, value=0, raw=0;
    size_t shifts=0;
    void advance() {
        const unsigned next=look.remaining() ? look.get(1) : 0;
        value=value*2+next;
        raw=(raw*2+next)&(half-1);
    }
public:
    explicit Arithmetic(Bits& in) : source(in),look(in) {
        for (int i=0;i<30;++i) advance();
        require(value<half);
    }
    unsigned target() const { return std::min(unit-1,value/(width/unit)); }
    void consume(unsigned left,unsigned right) {
        require(left<right && right<=unit);
        const auto step=width/unit;
        const auto lo=left*step, hi=right==unit ? width : step*right;
        require(lo<=value && value<hi);
        width=hi-lo;
        value-=lo;
        while (width<=half/2) {
            require(++shifts<=source.remaining(),Error::truncated);
            width*=2;
            advance();
        }
    }
    unsigned symbol(const std::array<unsigned,33>& cdf) {
        auto it=std::upper_bound(cdf.begin(),cdf.end(),target());
        require(it!=cdf.begin() && it!=cdf.end());
        consume(it[-1],*it);
        return unsigned(it-cdf.begin()-1);
    }
    void finish() {
        const auto lower=half+raw-value;
        // Largest aligned binary subinterval contained in [lower,lower+width).
        for (unsigned n=1;n<=30;++n) {
            const unsigned size=1u<<(30-n);
            const unsigned left=(lower+size-1)&~(size-1);
            if (left+size<=lower+width) {
                source.skip(shifts+n);
                return;
            }
        }
        throw Error::malformed;
    }
};
}
