#include "movie.hpp"
#include "bits.hpp"

namespace ac4 {
using namespace detail;
namespace {
void contentDsi(Bits& b) {
    if (b.flag()) {
        b.skip(3);
        if (b.flag()) b.skip(8*b.get(6));
    }
}
void substreamDsi(Bits& b) {
    const auto mode = b.get(5);
    b.skip(2);
    if (b.flag()) b.skip(5);
    if (mode >= 7 && mode <= 10) b.skip(1);
    contentDsi(b);
}
void groupDsi(Bits& b) {
    b.skip(2);
    const bool channel = b.flag();
    const auto count = b.get(8);
    for (unsigned i=0; i<count; ++i) {
        b.skip(2);
        if (b.flag()) b.skip(5);
        if (channel) b.skip(24);
        else {
            if (b.flag()) {
                if (!b.flag()) b.skip(4);
                b.skip(6);
            }
            b.skip(4);
        }
    }
    contentDsi(b);
}
void modernFields(Bits& b, Description& d) {
    if (b.flag()) {
        const auto mode = b.get(5);
        d.channelMode = mode;
        if (mode >= 11 && mode <= 14) b.skip(3);
        d.channels=b.get(24);
    }
    if (b.flag() && b.flag()) b.skip(2);
    if (b.flag()) {
        d.enabled = b.flag();
        b.skip(8*b.get(8));
    }
}
void modernTail(Bits& b, Description& d) {
    if (b.flag()) b.skip(66);
    if (b.flag()) {
        b.align();
        b.skip(8*b.get(16));
        b.skip(11*b.get(5));
    }
    b.align();
    if (b.remaining() >= 8) {
        b.skip(1);
        d.immersive=b.flag();
        b.skip(4);
        if (b.flag()) d.id = b.get(9);
        else b.skip(1);
    }
}
void description(Bits& b, Description& d, bool envelope) {
    bool single = !envelope && b.flag();
    d.config = b.get(5);
    if (!envelope) d.version = b.get(5);
    else single = d.config == 31;
    const bool modern = envelope && d.version == 1;
    d.understood = (modern || d.version == 0) && (single || d.config <= 6);
    bool extra = true;
    if (d.config != 6) {
        d.compatibility = b.get(3);
        if (b.flag()) d.id = b.get(5);
        b.skip(modern ? 19 : 17);
        if (modern) modernFields(b,d);
        else if (envelope) b.skip(24);
        unsigned count = 1;
        if (!single) {
            b.skip(1);
            if (d.config <= 4) count = d.config < 3 ? 2 : 3;
            else if (d.config == 5 && modern) count = 2+b.get(3);
            else if (d.config > 5) {
                count = 0;
                b.skip(8*b.get(7));
            }
        }
        for (unsigned i=0; i<count; ++i) {
            if (modern) groupDsi(b);
            else substreamDsi(b);
        }
        d.preVirtualized=b.flag();
        extra = b.flag();
    }
    if (extra) b.skip(15*b.get(7));
    if (modern) modernTail(b,d);
    b.align();
}
}

Dsi dac4(Bytes body) {
    require(body.size() <= (1u<<20),Error::limit);
    Bits b(body);
    Dsi info;
    info.version = b.get(3);
    require(info.version <= 1,Error::unsupported);
    info.bitstreamVersion = b.get(7);
    require(info.bitstreamVersion <= 2,Error::unsupported);
    info.baseHz = b.flag() ? 48000 : 44100;
    info.rate = b.get(4);
    require(info.rate <= 13 && (info.baseHz == 48000 || info.rate == 13));
    const auto count = b.get(9);
    if (info.version == 1) {
        if (info.bitstreamVersion > 1 && b.flag()) {
            info.program = b.get(16);
            if (b.flag()) b.skip(128);
        }
        b.skip(66);
        b.align();
    }
    for (unsigned i=0; i<count; ++i) {
        auto& d = info.presentations.emplace_back();
        if (info.version == 0) description(b,d,false);
        else {
            d.version = b.get(8);
            auto size = b.get(8);
            if (size == 255) size += b.get(16);
            auto payload = b.take(8*size);
            if (d.version <= 1) description(payload,d,true);
        }
    }
    return info;
}

std::optional<unsigned> match(const Description& d, const Frame& f) {
    if (!d.understood || !d.enabled || (!d.id && f.presentations.size() != 1)) return {};
    std::optional<unsigned> result;
    for (unsigned i=0; i<f.presentations.size(); ++i) {
        const auto& p = f.presentations[i];
        if (p.id != d.id || p.version != d.version || !p.enabled) continue;
        if (result) return {};
        result = i;
    }
    return result;
}
}
