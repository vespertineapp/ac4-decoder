#include "recovery.hpp"
#include "bits.hpp"
namespace ac4 {
using namespace detail;
namespace {
bool tag(Bytes b) {return b.size()>=3 && b[0]=='I' && b[1]=='D' && b[2]=='3';}
}
bool rawPrefix(Bytes b) noexcept {return (!b.empty() && b.front()==0xac) || tag(b);}
size_t tagBytes(Bytes b) {
    if (!tag(b)) return 0;
    require(b.size()>=10,Error::truncated);
    require((b[3]==3 || b[3]==4) && b[4]!=255 && !(b[5]&(b[3]==3?31:15)),Error::unsupported);
    unsigned n=0;
    for (unsigned j=6;j<10;++j) {
        require(b[j]<128);
        n=128*n+b[j];
    }
    const bool footer=b[5]&16;
    require(n<=(16u<<20),Error::limit);
    size_t end=10+n;
    require(end+10*footer<=b.size(),Error::truncated);
    if (footer) {
        require(b[end]=='3' && b[end+1]=='D' && b[end+2]=='I');
        for (unsigned k=3;k<10;++k) require(b[end+k]==b[k]);
    }
    return end+10*footer;
}
RawIndex scanRaw(Bytes data,bool recover) {
    require(data.size()<=(256u<<20),Error::limit);
    RawIndex index;
    std::optional<Frame> previous;
    size_t pos=0,work=0,retries=0;
    bool lost=false;
    while (pos<data.size()) {
        auto rest=data.subspan(pos);
        if (lost && rest.front()!=0xac) {
            ++index.discarded;
            ++pos;
            continue;
        }
        if (!lost && tag(rest)) {
            size_t n=tagBytes(rest);
            require(++index.tags<=65536,Error::limit);
            pos+=n;
            continue;
        }
        require(index.frames.size()<1000000 && retries<=65536,Error::limit);
        if (rest.size()>=4 && rest[0]==0xac && rest[1]==0x41) {
            unsigned size=unsigned(rest[2])*256+rest[3];
            if (size==65535 && rest.size()>=7) size=(rest[4]<<16)|(rest[5]<<8)|rest[6];
            if (size<=rest.size()) work+=size;
        }
        require(work<=4*data.size(),Error::limit);
        try {
            auto h=ac4::sync(rest);
            auto f=parse(rest.subspan(h.header,h.length),previous?&*previous:nullptr);
            unsigned missing=0;
            if (previous && f.sourceChange && previous->sequence && f.sequence &&
                previous->rate==f.rate && previous->baseHz==f.baseHz) {
                auto distance=(1020+f.sequence-previous->sequence)%1020;
                if (distance>1 && distance<=65) missing=distance-1;
            }
            index.frames.push_back({pos+h.header,h.length,f.sequence,f.rate,f.baseHz,
                                    f.phase,f.samples,missing,f.independent,lost || f.sourceChange});
            previous=std::move(f);
            pos+=h.total;
            lost=false;
        } catch (Error error) {
            if (!recover || error==Error::unsupported || error==Error::limit) throw;
            ++pos;
            ++index.discarded;
            ++retries;
            lost=true;
        }
    }
    require(!index.frames.empty(),Error::truncated);
    return index;
}
}
