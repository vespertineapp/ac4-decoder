#include "toc.hpp"
#include <bit>

namespace ac4::detail {
namespace {
constexpr unsigned maxGroups = 512;

void content(Bits& b, Group& g) {
    if (!b.flag()) return;
    g.classifier = b.get(3);
    if (!b.flag()) return;
    g.serialized = b.flag();
    if (g.serialized) g.startsTag = b.flag();
    const unsigned bytes = g.serialized ? 2 : b.get(6);
    for (unsigned i=0; i<bytes; ++i) g.language.push_back(b.get(8));
}

void emdf(Bits& b, Presentation& p) {
    b.extended(2);
    b.extended(3,3);
    if (b.flag()) p.emdf.push_back(b.extended(2));
    constexpr unsigned sizes[] = {0,1,4,16};
    const unsigned first = sizes[b.get(2)];
    b.skip(8*(first+sizes[b.get(2)]));
}

unsigned channelMode(Bits& b, bool legacy) {
    if (!b.flag()) return 0;
    if (!b.flag()) return 1;
    const unsigned pair = b.get(2);
    if (pair != 3) return pair+2;
    const unsigned triple = b.get(3);
    if (triple < 6) return triple+5;
    require(!legacy, Error::unsupported);
    if (triple == 6) return 11+b.get(1);
    const auto suffix = b.get(2);
    require(suffix < 3, Error::unsupported);
    return 13+suffix;
}

void isf(Bits& b,Assignment& map,unsigned maxSignals) {
    constexpr unsigned counts[] = {4,8,10,14,15,30};
    const auto id = b.get(3);
    require(id < 6 && counts[id] <= maxSignals);
    map.isf=id;
    map.speakers.assign(counts[id],Anchor::Isf);
}

void bedMask(Bits& b,Assignment& map,unsigned signals,bool direct) {
    map.bed=true;
    auto add=[&](unsigned i) {
        if (direct || (i!=3 && i!=16)) map.speakers.push_back(Anchor(i));
    };
    if (b.flag()) {
        auto code=b.get(3);
        add(0);add(1);
        if (code) add(2);
        if (code>=2) { add(3);add(4);add(5); }
        if (code>=5) { add(6);add(7); }
        if (code==3 || code==6) { add(10);add(11); }
        if (code==4 || code==7) { add(8);add(9);add(12);add(13); }
    } else if (direct || b.flag()) {
        if (b.flag()) {
            for (unsigned i=0;i<17;++i) if (b.flag()) add(i);
        } else {
            for (unsigned i=0;i<17;) {
                const unsigned n=i==2 || i==3 || i==16 ? 1:2;
                if (b.flag()) for (unsigned j=0;j<n;++j) add(i+j);
                i+=n;
            }
        }
    } else {
        const unsigned count = 1 + b.get(std::bit_width(signals-1));
        require(count <= signals && count<=b.remaining()/4);
        for (unsigned i=0; i<count; ++i) add(b.get(4));
    }
    require(map.speakers.size()<=signals);
}

void assignment(Bits& b,Assignment& map,unsigned signals) {
    if (b.flag()) return;
    if (b.flag()) isf(b,map,signals);
    else bedMask(b,map,signals,false);
}

void ajoc(Bits& b, Audio& a) {
    a.kind = Kind::ajoc;
    a.lfe = b.flag();
    a.staticDownmix = b.flag();
    a.downmix = a.staticDownmix ? 5 : 1+b.get(4);
    if (!a.staticDownmix) assignment(b,a.core,a.downmix);
    else {
        a.core.bed=true;
        a.core.speakers={Anchor::Left,Anchor::Right,Anchor::Center,Anchor::SideLeft,Anchor::SideRight};
    }
    if (b.flag()) {
        a.commonBit=unsigned(b.position());
        if (!b.flag()) b.skip(5);
        b.skip(1);
        if (b.flag()) b.skip(8*(1+limited(b.extended(1),frameLimit-1)));
    }
    a.upmix = 1+limited(b.extended(4,3),maxStreams-1);
    assignment(b,a.layout,a.upmix);
}

void objects(Bits& b, Audio& a) {
    a.kind = Kind::object;
    const auto id = b.get(3);
    require(id < 5);
    a.objects = id+(id==4);
    if (b.flag()) a.lfe=b.flag();
    else if (b.flag()) {
        a.layout.bed=true;
        if (b.flag()) {
            bedMask(b,a.layout,17,true);
            for (auto anchor:a.layout.speakers) if (anchor==Anchor::Lfe || anchor==Anchor::Lfe2)
                a.lfe=true;
        } else a.layout.continuation=true;
    } else if (b.flag()) {
        if (b.flag()) isf(b,a.layout,30);
        else a.layout.continuation=true;
    } else {
        a.layout.reserved=true;
        b.skip(8*b.get(4));
    }
    a.objects+=a.lfe;
}

void channel(Bits& b, Audio& a, bool legacy) {
    a.channelMode = channelMode(b,legacy);
    if (*a.channelMode >= 11 && *a.channelMode <= 14) a.presence = b.get(4);
}

void audioInfo(Bits& b, Audio& a, Group& g, unsigned factor, bool fs48, bool legacy) {
    if (fs48 && b.flag()) a.sampleMultiplier = b.flag() ? 4 : 2;
    if (b.flag()) {
        const auto code = b.get(3);
        a.bitrateIndex = (code & 1) ? 4 + (code >> 1)*4 + b.get(2) : code >> 1;
    }
    if (a.channelMode && *a.channelMode >= 7 && *a.channelMode <= 10)
        a.additionalBase = b.flag();
    if (legacy) content(b,g);
    a.ndot = b.get(factor);
    if (g.present) {
        a.index = b.extended(2);
        if (g.hsf) a.hsfIndex = b.extended(2);
    }
}

unsigned multiple(Bits& b) { return 2 + limited(b.extended(2),maxGroups-2); }

class Toc {
    Frame& f;
    // Aggregate limits also cover repeated declarations and explicit group references.
    unsigned budget = 4*maxStreams;
    std::vector<unsigned> factors;

    void charge(unsigned n) {
        require(n <= budget, Error::limit);
        budget -= n;
    }
    void group(Bits& b, unsigned factor) {
        require(f.groups.size() < maxGroups, Error::limit);
        Group& g = f.groups.emplace_back();
        g.present = b.flag();
        g.hsf = b.flag();
        const unsigned n = b.flag() ? 1 : multiple(b);
        charge(n);
        const bool channels = b.flag();
        if (!channels && b.flag()) {
            g.oamdIndependent = b.flag();
            if (g.present) g.oamd = b.extended(2);
        }
        for (unsigned i=0; i<n; ++i) {
            Audio& a = g.audio.emplace_back();
            a.version = 1;
            if (channels) {
                if (f.version == 1) a.version = b.get(1);
                channel(b,a,false);
            } else if (b.flag()) ajoc(b,a);
            else objects(b,a);
            audioInfo(b,a,g,factor,f.baseHz == 48000,false);
        }
        content(b,g);
    }
    void groupRef(Bits& b, Presentation& p) {
        if (f.version == 1) {
            p.groups.push_back(unsigned(f.groups.size()));
            group(b,p.factor);
            return;
        }
        const auto id = limited(b.extended(3),maxGroups-1);
        if (factors.size() <= id) factors.resize(id+1);
        require(factors[id] == 0 || factors[id] == p.factor);
        factors[id] = p.factor;
        p.groups.push_back(id);
    }
    void legacyGroup(Bits& b, Presentation& p, bool hsf) {
        require(f.groups.size() < maxGroups, Error::limit);
        p.groups.push_back(unsigned(f.groups.size()));
        auto& g = f.groups.emplace_back();
        g.present = true;
        g.hsf = hsf;
        auto& a = g.audio.emplace_back();
        channel(b,a,true);
        audioInfo(b,a,g,p.factor,f.baseHz == 48000,true);
    }
    void rateInfo(Bits& b, Presentation& p, bool modern) const {
        const unsigned r = f.rate;
        if (r >= 2 && r <= 4) {
            if (b.flag()) p.factor = b.flag() ? 4 : 2;
        } else if (r <= 1 || (r >= 7 && r <= 9)) {
            if (b.flag()) p.factor = 2;
        }
        if (!modern) return;
        if (r >= 5 && r <= 9 && p.factor == 1 && b.flag()) p.fraction = 2;
        if (r >= 10 && r <= 12 && b.flag()) p.fraction = b.flag() ? 4 : 2;
    }
    void extension(Bits& b, Presentation& p, bool modern) {
        unsigned n = b.get(5);
        if (b.flag()) n += b.variable(2,frameLimit >> 5) << 5;
        Bits inner = b.take(8*n);
        // A legacy wrapper is allowed only once. The modern grammar cannot recurse.
        if (!modern && f.version == 1 && p.config == 7 && p.version == 1) {
            Presentation nested;
            nested.version = p.version;
            nested.compatibility = p.compatibility;
            presentation(inner,nested,true);
            nested.emdf.insert(nested.emdf.end(),p.emdf.begin(),p.emdf.end());
            p = std::move(nested);
        } else p.enabled = false;
    }
    void presentation(Bits& b, Presentation& p, bool modern) {
        const bool single = b.flag();
        if (!single) p.config = b.extended(3);
        const bool wrapped = modern && f.version == 1;
        if (!wrapped) while (b.flag()) limited(++p.version,255);
        if (p.version > 2) p.enabled = false;
        bool additional = true;
        if (p.config != 6) {
            if (!wrapped) p.compatibility = b.get(3);
            if (b.flag()) p.id = b.variable(2);
            rateInfo(b,p,modern);
            emdf(b,p);
            if (modern && b.flag()) p.enabled &= b.flag();
            bool hsf = false;
            if (!single) {
                if (modern) p.multiPID = b.flag();
                else hsf = b.flag();
            }
            if (single || *p.config <= 5) {
                unsigned n = 1;
                if (!single && *p.config < 5) n = *p.config < 3 ? 2 : 3;
                if (modern && p.config == 5) n = multiple(b);
                charge(n);
                for (unsigned i=0; i<n; ++i) {
                    if (modern) groupRef(b,p);
                    else legacyGroup(b,p,hsf && i == 0);
                }
            } else extension(b,p,modern);
            p.preVirtualized |= b.flag();
            additional = b.flag();
            if (modern) {
                p.alternative = b.flag();
                p.independent = b.flag();
                p.metadata = b.extended(2);
            }
        }
        if (additional) {
            unsigned n = b.get(2);
            if (!n) n = 4 + b.variable(2,maxStreams-4);
            charge(n);
            for (unsigned i=0; i<n; ++i) emdf(b,p);
        }
    }
public:
    explicit Toc(Frame& frame) : f(frame) {}
    void read(Bits& b, unsigned count) {
        const bool modern = f.version == 2;
        if (modern && b.flag()) {
            f.program = b.get(16);
            if (b.flag()) for (int i=0; i<16; ++i) f.uuid.push_back(b.get(8));
        }
        for (unsigned i=0; i<count; ++i) presentation(b,f.presentations.emplace_back(),modern);
        for (unsigned factor : factors) {
            require(factor != 0, Error::unsupported);
            group(b,factor);
        }
    }
};
}
void presentations(Bits& b, Frame& f, unsigned count) { Toc(f).read(b,count); }

unsigned presentationIndex(const Frame& f,std::optional<unsigned> index,std::optional<unsigned> id) {
    if (index) {
        require(*index<f.presentations.size(),Error::range);
        require(f.presentations[*index].enabled,Error::unsupported);
        return *index;
    }
    require(id.has_value(),Error::unsupported);
    std::optional<unsigned> found;
    bool present=false;
    for (unsigned i=0;i<f.presentations.size();++i) {
        const auto& p=f.presentations[i];
        if (p.id!=id) continue;
        present=true;
        if (!p.enabled) continue;
        require(!found,Error::unsupported);
        found=i;
    }
    require(present,Error::range);
    require(found.has_value(),Error::unsupported);
    return *found;
}

void validateReferences(const Frame& f) {
    const auto n = f.streams.size();
    auto check = [n](std::optional<unsigned> index, unsigned count = 1) {
        if (index) require(*index < n && count <= n-*index);
    };
    for (auto& p : f.presentations) {
        check(p.metadata);
        for (unsigned index : p.emdf) check(index);
        for (unsigned id : p.groups) {
            require(id < f.groups.size());
            auto& g = f.groups[id];
            check(g.oamd);
            for (auto& a : g.audio) {
                check(a.index,p.factor);
                check(a.hsfIndex);
            }
        }
    }
}
}
