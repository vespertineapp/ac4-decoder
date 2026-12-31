#include "toc.hpp"
namespace ac4 {
using namespace detail;

static unsigned crc16(Bytes data) {
    unsigned reg = 0;
    for (unsigned byte : data) {
        reg ^= byte << 8;
        for (int n = 0; n < 8; ++n)
            reg = ((reg << 1) & 0xffff) ^ ((reg & 0x8000) ? 0x8005 : 0);
    }
    return reg;
}

Sync sync(Bytes input) {
    Bits b(input.first(input.size() < 7 ? input.size() : 7));
    const auto word = b.get(16);
    require(word == 0xac40 || word == 0xac41, Error::badSync);
    unsigned length = b.get(16);
    if (length == 0xffff) length = b.get(24);
    require(length != 0);
    const auto header = unsigned(b.position()/8);
    const bool crc = word == 0xac41;
    const auto total = header + length + (crc ? 2 : 0);
    require(total <= input.size(), Error::truncated);
    if (crc) require(crc16(input.subspan(2,total-2)) == 0, Error::crc);
    return {header,length,total,crc};
}

static void clockInfo(Bits& b, Frame& f, const Frame* prev) {
    f.sequence = b.get(10);
    require(f.sequence <= 1020);
    if (b.flag()) {
        f.waitCode = b.get(3);
        if (*f.waitCode) f.brCode = b.get(2);
    }
    f.baseHz = b.flag() ? 48000 : 44100;
    f.rate = b.get(4);
    require(f.rate <= 13 && (f.baseHz == 48000 || f.rate == 13));
    f.independent = b.flag();
    if (prev) {
        const auto p = prev->sequence;
        f.sourceChange = !(f.sequence == p+1 || (p == 1020 && f.sequence == 1) ||
                           (p == 0 && f.sequence != 0));
    }
    f.phase = f.sequence ? f.sequence % 5 : prev ? (prev->phase+1)%5 : 0;
    constexpr unsigned internal[] = {1920,1920,2048,1536,1536,960,960,1024,768,768,512,384,384,2048};
    // Durations in fifths of one output sample. Difference of floors gives Part 2 table 47.
    constexpr unsigned duration[] = {10010,10000,9600,8008,8000,5005,5000,4800,4004,4000,2400,2002,2000,10240};
    f.internalSamples = internal[f.rate];
    f.samples = duration[f.rate]*(f.phase+1)/5 - duration[f.rate]*f.phase/5;
}

static void indexTable(Bits& b, Frame& f, unsigned bytes) {
    auto count = b.get(2);
    if (!count) count = 4 + b.variable(2,maxStreams-4);
    f.explicitSizes = count != 1 || b.flag();
    if (f.explicitSizes) require(count <= b.remaining()/11, Error::truncated);
    f.streams.resize(count);
    if (f.explicitSizes) for (auto& s : f.streams) {
        const bool more = b.flag();
        s.size = b.get(10);
        if (more) s.size += b.variable(2,frameLimit>>10) << 10;
    }
    b.align();
    f.tocBytes = unsigned(b.position()/8);
    require(f.leadingFill <= bytes - f.tocBytes, Error::truncated);
    unsigned start = f.tocBytes + f.leadingFill;
    for (auto& s : f.streams) {
        s.offset = start;
        if (!f.explicitSizes) s.size = bytes - start;
        require(s.size <= bytes - start, Error::truncated);
        start += s.size;
    }
    f.trailingFill = bytes - start;
}

Frame detail::readClock(Bytes raw,const Frame* previous) {
    Bits b(raw);
    Frame f;
    f.version=b.extended(2);
    require(f.version<=2,Error::unsupported);
    clockInfo(b,f,previous);
    return f;
}

Frame parse(Bytes raw,const Frame* previous) {
    return detail::readToc(Bits(raw),unsigned(raw.size()),previous);
}
Frame detail::readToc(Bits b,unsigned packetSize,const Frame* previous) {
    require(b.remaining()==size_t(packetSize)*8,Error::limit);
    Frame f;
    f.version = b.extended(2);
    require(f.version <= 2, Error::unsupported);
    clockInfo(b,f,previous);
    const unsigned count = b.flag() ? 1 : b.flag() ? 2 + b.variable(2,510) : 0;
    if (b.flag()) f.leadingFill = 1 + limited(b.extended(5,3),frameLimit-1);
    presentations(b,f,count);
    indexTable(b,f,packetSize);
    validateReferences(f);
    return f;
}
}
