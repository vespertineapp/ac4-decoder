#include "check.hpp"
using namespace test;

// Polynomial long division, independent of the register implementation.
static Data wrap(const Data& frame, bool crc) {
    Writer w;
    w.put(16, crc ? 0xac41 : 0xac40);
    if (frame.size() >= 65535) { w.put(16, 65535); w.put(24, frame.size()); }
    else w.put(16, frame.size());
    auto& out = w.data;
    out.insert(out.end(), frame.begin(), frame.end());
    if (crc) {
        Data d(out.begin() + 2, out.end());
        d.resize(d.size() + 2);
        for (size_t i = 0; i < (d.size()-2)*8; ++i) {
            if (d[i/8] & (128 >> (i%8)))
                for (unsigned j : {0,1,14,16}) d[(i+j)/8] ^= 128 >> ((i+j)%8);
        }
        out.insert(out.end(), d.end()-2, d.end());
    }
    return out;
}

TEST(sync_boundaries) {
    for (bool crc : {true,false}) for (unsigned n : {5,65534,65535,65536}) {
        Data src = wrap(Data(n, 0x57),crc);
        const auto h = sync(src);
        CHECK(h.header == (n < 65535 ? 4 : 7));
        CHECK(h.length == n && h.total == src.size() && h.protectedByCRC == crc);
        src.push_back(0xac);
        CHECK(sync(src).total == h.total);
        for (unsigned i = 0; i < h.total; ++i)
            rejects([&]{ sync(Bytes(src).first(i)); }, Error::truncated);
    }
    rejects([]{ sync(Data{0xac,0x40,0,0}); }, Error::malformed);
    rejects([]{ sync(Data{0xab,0x41,0,1,1}); }, Error::badSync);
}
TEST(crc_damage) {
    auto src = wrap(bare(), true);
    CHECK(sync(src).total == src.size());
    for (size_t i = 4; i < src.size(); ++i) for (unsigned mask = 1; mask <= 128; mask *= 2) {
        src[i] ^= mask;
        rejects([&]{ sync(src); },Error::crc);
        src[i] ^= mask;
    }
}
TEST(frame_rates) {
    constexpr unsigned five[] = {10010,10000,9600,8008,8000,5005,5000,4800,4004,4000,2400,2002,2000,10240};
    constexpr unsigned internal[] = {1920,1920,2048,1536,1536,960,960,1024,768,768,512,384,384,2048};
    for (unsigned r = 0; r < 14; ++r) {
        unsigned sum = 0;
        for (unsigned i = 0; i < 5; ++i) {
            auto f = parse(bare(r,i,true,i));
            CHECK(f.internalSamples == internal[r] && f.baseHz == 48000 && f.rate == r);
            CHECK(f.phase == i && f.waitCode == i && f.independent && f.sequence == i);
            CHECK(i ? f.brCode == 2 : !f.brCode);
            sum += f.samples;
            CHECK(sum == five[r]*(i+1)/5);
        }
    }
    auto f = parse(bare(13,1,false));
    CHECK(f.baseHz == 44100 && f.samples == 2048 && !f.waitCode);
    for (unsigned r = 0; r < 16; ++r) {
        if (r != 13) rejects([&]{ parse(bare(r,0,false)); },Error::malformed);
        if (r >= 14) rejects([&]{ parse(bare(r)); },Error::malformed);
    }
}
TEST(counter_phase) {
    auto f = parse(bare(3,1020));
    f = parse(bare(3,1),&f);
    CHECK(!f.sourceChange && f.phase == 1 && f.samples == 1602);
    f = parse(bare(3,0),&f);
    CHECK(f.sourceChange && f.phase == 2 && f.samples == 1601);
    f = parse(bare(3,17),&f);
    CHECK(!f.sourceChange && f.phase == 2);
    CHECK(parse(bare(3,20),&f).sourceChange);
    rejects([]{ parse(bare(3,1021)); },Error::malformed);
}
TEST(index_padding) {
    for (unsigned fill : {0,1,31,32,40,881}) {
        Writer w;
        w.prefix(0,13,0,0,fill);
        auto bytes = w.finish({1,1024,0,8195,2},fill,7);
        auto f = parse(bytes);
        CHECK(f.streams.size() == 5 && f.explicitSizes && f.trailingFill == 7);
        CHECK(f.leadingFill == fill && f.streams[0].offset == f.tocBytes+fill);
        CHECK(f.streams[3].size == 8195 && f.streams[3].offset == f.streams[0].offset+1025);
        CHECK(f.streams[4].offset+2+7 == bytes.size());
        for (unsigned i = 0; i < f.tocBytes+fill+9222; ++i)
            rejects([&]{ parse(Bytes(bytes).first(i)); });
    }
    Writer w;
    w.prefix(0,13,0,0);
    auto f = parse(w.finish({81},0,2,false));
    CHECK(!f.explicitSizes && f.streams[0].size == 83 && f.trailingFill == 0);
}
TEST(variable_limits) {
    Writer w;
    w.prefix(0,13,0,0);
    w.put(2,0);
    for (int i = 0; i < 32; ++i) w.put(3,7);
    rejects([&]{parse(w.data);}, Error::limit);
    rejects([]{parse(Data{255,255,255,255,255,255,255,255});}, Error::limit);
    Writer v;
    v.prefix(3,13,0,0);
    rejects([&]{parse(v.finish());}, Error::unsupported);
}
