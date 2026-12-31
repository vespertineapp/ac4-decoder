#pragma once
#include "ac4.hpp"
#include <limits>

namespace ac4::detail {
constexpr unsigned frameLimit = 0xffffff;
constexpr unsigned maxStreams = 4096;
inline void require(bool ok, Error why = Error::malformed) {
    if (!ok) throw why;
}
inline unsigned limited(unsigned n, unsigned high) {
    require(n <= high, Error::limit);
    return n;
}

// For the first TOC only. No speculative access to audio bytes.
struct ByteSource {
    virtual uint8_t byteAt(size_t offset)=0;
protected:
    ~ByteSource()=default;
};

class Bits {
    Bytes bytes;
    size_t at = 0, end;
    ByteSource* source{};
public:
    explicit Bits(Bytes data) : bytes(data), end(0) {
        require(data.size() <= frameLimit, Error::limit);
        end = data.size() * 8;
    }
    Bits(ByteSource& input,size_t size):end(0),source(&input) {
        require(size<=frameLimit,Error::limit);
        end=size*8;
    }
    size_t position() const { return at; }
    size_t remaining() const { return end - at; }
    void skip(size_t n) {
        require(n <= remaining(), Error::truncated);
        at += n;
    }
    Bits take(size_t n) {
        auto part=*this;
        skip(n);
        part.end=at;
        return part;
    }
    void align() { skip((8 - at % 8) % 8); }
    unsigned get(unsigned n) {
        require(n <= 32, Error::limit);
        require(n <= remaining(), Error::truncated);
        unsigned value = 0;
        while (n) {
            const unsigned avail = 8 - at % 8;
            const unsigned k = n < avail ? n : avail;
            auto byte=source?source->byteAt(at/8):bytes[at/8];
            value = (value << k) | ((byte >> (avail-k)) & ((1u<<k)-1));
            at += k;
            n -= k;
        }
        return value;
    }
    bool flag() { return get(1) != 0; }
    unsigned variable(unsigned width, unsigned limit = UINT32_MAX) {
        require(width >= 1 && width <= 11, Error::limit);
        uint64_t value = 0;
        for (;;) {
            value += get(width);
            require(value <= limit, Error::limit);
            if (!flag()) return unsigned(value);
            value = (value + 1) << width;
        }
    }
    unsigned extended(unsigned n, unsigned width = 2) {
        require(n && n <= 31, Error::limit);
        const unsigned base = get(n);
        return base == (1u << n)-1 ? base + variable(width, UINT32_MAX-base) : base;
    }
};
}
