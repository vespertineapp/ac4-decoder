#include "packet_reader.hpp"
#include "movie.hpp"
#include "status.hpp"
#include <algorithm>
#include <array>
#include <new>

namespace ac4::detail {
VAC4Status validateReader(const VAC4Reader* r,VAC4Input input) {
    if (!r || !r->size || !r->read_at ||
        bool(r->sample_count)!=bool(r->sample_at) ||
        bool(r->dac4_bytes)!=bool(r->dac4) ||
        (input!=VAC4_STREAM && input!=VAC4_MP4) ||
        (input==VAC4_MP4 && (r->sample_count || r->dac4_bytes))) return VAC4_INVALID;
    if (r->sample_count>1400000 || r->dac4_bytes>65536) return VAC4_LIMIT;
    return VAC4_OK;
}

Bytes PacketReader::payload(PacketLocation packet,std::vector<uint8_t>& storage) const {
    const auto [offset,size,crc,extended]=packet;
    require(size>=3 && size<=frameLimit,Error::limit);
    const unsigned prefix=crc?(extended?7:4):0;
    require(offset>=prefix);
    storage.resize(prefix+size+(crc?2:0));
    fetch(offset-prefix,storage);
    if (crc) {
        const auto header=ac4::sync(storage);
        require(header.protectedByCRC && header.header==prefix && header.length==size);
    }
    return Bytes(storage).subspan(prefix,size);
}

Frame PacketReader::toc(uint64_t offset,unsigned size) const {
    struct Header final : detail::ByteSource {
        const PacketReader& state;
        uint64_t base;
        size_t cached=SIZE_MAX;
        uint8_t value{};
        Header(const PacketReader& source,uint64_t offset):state(source),base(offset) {}
        uint8_t byteAt(size_t index) override {
            if (index!=cached) {
                state.fetch(base+index,std::span(&value,1));
                cached=index;
            }
            return value;
        }
    } header(*this,offset);
    return detail::readToc(detail::Bits(header,size),size,nullptr);
}

std::optional<PacketLocation> PacketReader::next() {
    while (r.sample_at?index<r.sample_count:offset<r.size) {
        uint32_t size=0;
        bool crc=false,extended=false;
        if (r.sample_at) {
            if (r.sample_at(r.context,index,&offset,&size)!=1) throw VAC4_IO;
        } else {
            std::array<uint8_t,10> b{};
            auto head=std::span(b);
            fetch(offset,head.first(4));
            if (b[0]=='I' && b[1]=='D' && b[2]=='3') {
                require(++tags<=65536,Error::limit);
                fetch(offset+4,head.subspan(4));
                require((b[3]==3 || b[3]==4) && b[4]!=255 &&
                        !(b[5]&(b[3]==3?31:15)),Error::unsupported);
                unsigned length=0;
                for (unsigned k=6;k<10;++k) {
                    require(b[k]<128);
                    length=length*128+b[k];
                }
                require(length<=(16u<<20),Error::limit);
                require(length<=r.size-offset-10,Error::truncated);
                offset+=10+length;
                if (b[5]&16) {
                    std::array<uint8_t,10> footer{};
                    fetch(offset,footer);
                    require(footer[0]=='3' && footer[1]=='D' && footer[2]=='I' &&
                            std::equal(footer.begin()+3,footer.end(),b.begin()+3));
                    offset+=10;
                }
                continue;
            }
            require(b[0]==0xac && (b[1]==0x40 || b[1]==0x41),Error::badSync);
            crc=b[1]==0x41;
            size=b[2]*256u+b[3];
            offset+=4;
            if (size==65535) {
                fetch(offset,head.first(3));
                size=(b[0]<<16)|(b[1]<<8)|b[2];
                offset+=3;
                extended=true;
            }
        }
        require(size>=3 && size<=detail::frameLimit && offset<=r.size &&
                size+2*unsigned(crc)<=r.size-offset,Error::truncated);
        PacketLocation packet{offset,size,crc,extended};
        offset+=size+2*unsigned(crc);
        ++index;
        return packet;
    }
    return {};
}
}

namespace {
using namespace ac4;
VAC4Track track(const Frame& frame,unsigned index) {
    const auto& p=frame.presentations[index];
    VAC4Track result{};
    result.index=index;
    result.id=p.id.value_or(0);
    result.version=p.version;
    result.groups=unsigned(p.groups.size());
    auto& flags=result.flags;
    if (p.id) flags|=VAC4_HAS_ID;
    if (p.enabled) flags|=VAC4_ENABLED;
    if (p.multiPID) flags|=VAC4_MULTIPID;
    if (p.preVirtualized) flags|=VAC4_PREVIRTUALIZED;
    if (p.alternative) flags|=VAC4_ALTERNATIVE;
    for (size_t i=0;i<p.groups.size();++i) {
        const auto& g=frame.groups[p.groups[i]];
        if (g.hsf) flags|=VAC4_HSF;
        if (g.serialized) flags|=VAC4_LANGUAGE_FRAGMENT;
        else if (!result.language[0] && g.language.size()<sizeof(result.language) &&
                 std::all_of(g.language.begin(),g.language.end(),[](unsigned char c) {
                     return (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='-';
                 })) std::copy(g.language.begin(),g.language.end(),result.language);
        if (g.classifier==2 || g.classifier==3 || g.classifier==5 ||
            (p.config==2 && i==1) || ((p.config==3 || p.config==4) && i==2))
            flags|=VAC4_ASSOCIATED;
        for (const auto& a:g.audio) {
            switch (a.kind) {
                case Kind::channel: flags|=VAC4_CHANNELS; break;
                case Kind::object: flags|=VAC4_DIRECT; result.objects+=a.objects-a.lfe; break;
                case Kind::ajoc: flags|=VAC4_AJOC; result.objects+=a.upmix; break;
            }
        }
    }
    return result;
}
}
extern "C" VAC4Status vac4_catalogue(const VAC4Reader* reader,VAC4Input input,
                                      VAC4Track* tracks,size_t capacity,size_t* count) {
    if (!count) return VAC4_INVALID;
    *count=0;
    if (!tracks && capacity) return VAC4_INVALID;
    if (auto rc=detail::validateReader(reader,input); rc!=VAC4_OK) return rc;
    try {
        detail::PacketReader packets(*reader);
        Frame frame;
        if (input==VAC4_MP4) {
            const auto first=firstMovieSample(*reader);
            frame=packets.toc(first.offset,first.size);
        } else {
            auto first=packets.next();
            detail::require(first.has_value(),Error::truncated);
            frame=packets.toc(first->offset,first->size);
        }
        *count=frame.presentations.size();
        for (unsigned i=0;i<std::min(capacity,*count);++i) tracks[i]=track(frame,i);
        return VAC4_OK;
    } catch (VAC4Status e) {return e;}
    catch (Error e) {return status(e);}
    catch (const std::bad_alloc&) {return VAC4_MEMORY;}
    catch (...) {return VAC4_INTERNAL;}
}
