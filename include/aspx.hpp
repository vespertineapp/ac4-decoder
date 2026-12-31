#pragma once
#include "asf.hpp"
#include "prefix.hpp"
#include "qmf.hpp"

namespace ac4 {
using TrackPair=std::array<unsigned,2>;
std::vector<TrackPair> aspxGroups(unsigned mode,unsigned codec);
struct AspxTables {
    std::array<std::vector<unsigned>,2> templates;
    std::array<detail::Prefix,18> books;
    double chirp[4][4]{};
    std::array<std::complex<double>,512> noise;
    explicit AspxTables(Bytes data);
};
struct AspxGrid {
    std::vector<unsigned> master,high,low,noise;
    unsigned slots{},stride{};
};
struct Envelope {
    unsigned first{},last{};
    bool high{},temporal{};
    std::array<int,64> quant{};
    std::array<double,64> value{};
};
struct AspxChannel {
    unsigned type{};
    int pointer{-1};
    bool coarse{};
    std::vector<Envelope> signal,noise;
    std::array<unsigned,5> tna{};
    std::array<bool,22> harmonic{},frequency{};
    std::array<bool,16> time{};
};
struct AspxFrame {
    AspxGrid grid;
    AspxChannel ch[2];
    bool balance{};
    size_t endBit{};
};
class AspxState {
    struct Previous {
        Envelope signal,noise;
        bool variable{};
    };
    Previous prev[2];
    unsigned channels{},offset{},length{};
public:
    AspxFrame read(const AspxTables&,Bytes,size_t bit,const ExtensionConfig&,
                   unsigned base,unsigned count,bool independent);
};
}
