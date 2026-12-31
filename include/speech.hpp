#pragma once
#include "ac4.hpp"
#include <array>

namespace ac4::detail {
class Bits;
class Draws {
    unsigned step=0, cycle, a, b;
    void advance() {
        if (++step==255) {
            step=0;
            ++a;
            cycle=(cycle+1)%256;
        }
        a=(a+step)%256;
        b=(b+1+cycle+step)%256;
    }
public:
    Draws(unsigned sequence=0) : cycle(sequence%256) {
        a=(cycle*32386)%256;
        b=(1+cycle+255*cycle*(255+cycle)/2)%256;
    }
    float next(const std::array<float,256>& table) {
        const float value=table[a]+table[b];
        advance();
        return value;
    }
    unsigned index() {
        const auto result=a;
        advance();
        return result;
    }
};

struct SpeechState {
    unsigned bands{},base{};
    int lag{};
    Draws noise,dither;
    std::array<int,19> envelope{};
    std::array<std::array<double,19>,4> levels{};
    std::array<std::array<double,320>,5> prior{};
};

struct Predictor {
    int radius{},depth{};
    std::vector<uint8_t> weights;
};
struct SpeechTables {
    std::array<unsigned,33> envCdf,gainCdf;
    std::array<unsigned,705> cdf;
    std::array<unsigned,256> dither;
    std::array<int,21> step,maxIndex;
    std::array<int,10> slopeLin,offsetLin;
    std::array<int,50> slopeDb,offsetDb;
    std::array<float,20> post;
    std::array<float,32> gain;
    std::array<std::array<unsigned,19>,8> widths;
    std::array<Predictor,37> prediction;
    void read(Bits&);
    void decode(Bits&,bool independent,unsigned base,SpeechState&,
                const std::array<float,256>& noise,std::span<double> lines,
                std::vector<unsigned>& windows) const;
};
}
