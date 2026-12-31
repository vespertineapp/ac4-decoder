#include "emdf.hpp"
#include "bits.hpp"
namespace ac4 {
using namespace detail;
unsigned detail::readEmdf(Bits& b) {
    unsigned count=0;
    while (b.extended(5,5)) {
        require(++count<=maxStreams,Error::limit);
        const bool offset=b.flag();
        if (offset) b.variable(11);
        if (b.flag()) b.variable(11);
        if (b.flag()) b.variable(2);
        require(!b.flag(),Error::unsupported); // I 4.3.15.2.8
        if (!b.flag()) {
            const bool aligned=!offset && b.flag();
            if (aligned) b.skip(2);
            if (offset || aligned) b.skip(7);
        }
        unsigned bytes=b.variable(8,frameLimit);
        b.skip(8*bytes);
    }
    // Table 18 ends the loop on the ID. I 4.3.15.1.1 also describes a
    // zero config and size. Accept both endings at an exact byte boundary.
    if (b.remaining()>7) require(b.get(15)==0);
    b.align();
    require(!b.remaining());
    return count;
}
unsigned emdfCount(Bytes data) {
    Bits b(data);
    return readEmdf(b);
}
void detail::validateAuxiliary(Bytes raw,const Frame& f,const Presentation& p) {
    if (p.emdf.empty()) return;
    std::vector<bool> used(f.streams.size());
    for (auto id:p.emdf) {
        require(id<used.size() && !used[id] && id!=p.metadata);
        used[id]=true;
        auto range=f.streams[id];
        require(range.offset<=raw.size() && range.size<=raw.size()-range.offset);
        emdfCount(raw.subspan(range.offset,range.size));
    }
    for (auto id:p.groups) {
        const auto& g=f.groups[id];
        if (g.oamd) require(!used[*g.oamd]);
        for (const auto& a:g.audio) {
            if (a.hsfIndex) require(!used[*a.hsfIndex]);
            if (a.index) for (unsigned i=0;i<p.factor;++i) require(!used[*a.index+i]);
        }
    }
}
}
