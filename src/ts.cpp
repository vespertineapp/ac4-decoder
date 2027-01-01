#include "ts.hpp"
#include "bits.hpp"
#include <algorithm>
#include <array>
#include <map>
#include <set>

namespace ac4 {
using detail::require;
namespace {
constexpr unsigned stride=188;
constexpr unsigned nullId=8191;
using Buffer=std::vector<uint8_t>;

constexpr size_t memoryLimit=256u<<20;
constexpr size_t readAhead=256u<<10;

struct Source {
    Bytes data;
    const VAC4Reader* reader{};
    uint64_t size,base{};
    Buffer cache;
    explicit Source(Bytes file):data(file),size(file.size()) {
        require(size<=memoryLimit,Error::limit);
    }
    explicit Source(const VAC4Reader& input):reader(&input),size(input.size) {
        require(input.read_at && !input.sample_at && !input.sample_count && !input.dac4 && !input.dac4_bytes,
                Error::container);
        require(size<=(uint64_t(64)<<30),Error::limit);
    }
    // The returned span expires on the next refill. A second pass for
    // programme maps starts at byte zero of the very same open file.
    Bytes view(uint64_t offset,size_t count) {
        require(offset<=size && count<=size-offset,Error::truncated);
        if (reader && (offset<base || offset-base+count>data.size())) {
            cache.resize(std::min<uint64_t>(readAhead,size-offset));
            require(count<=cache.size(),Error::limit);
            require(reader->read_at(reader->context,offset,cache.data(),cache.size())==cache.size(),Error::container);
            base=offset;
            data=cache;
        }
        return data.subspan(size_t(offset-base),count);
    }
};

// The timestamp prefix (M2TS) and parity suffix (204-byte TS) are
// outside the packet, including for identical-duplicate comparisons.
struct Packets {
    Source* source{};
    uint64_t offset{},remaining{};
    unsigned width{},head{},tail{};
    Bytes next() {
        auto packet=source->view(offset,stride);
        offset+=width;
        --remaining;
        return packet;
    }
};
Packets boundaries(Source& source,bool trim) {
    require(source.size>=stride,Error::truncated);
    // At most seven strides past one partial leading packet, plus
    // four bytes for the timestamp in the 192-byte packet format.
    auto probe=source.view(0,std::min<uint64_t>(source.size,9*204));
    Packets best;
    unsigned score=0;
    bool aligned=false;
    for (unsigned width:{188u,192u,204u}) {
        if (!trim && source.size%width) continue;
        aligned=true;
        const unsigned prefix=width==192?4:0;
        for (unsigned head=0;head<(trim?width:1) && head+width<=source.size;++head) {
            const unsigned tail=(source.size-head)%width;
            const auto count=(source.size-head)/width;
            const unsigned probes=std::min<uint64_t>(8,count);
            // A single 0x47 cannot distinguish a broken pair of 188-byte
            // packets from a single 204-byte packet with long trims.
            if (probes==1 && source.size>=2*stride) continue;
            unsigned i=0;
            while (i<probes && probe[head+prefix+i*width]==71) ++i;
            if (i!=probes) continue;
            // Prefer a longer run of syncs, then an exact unit count.
            // Never search again after choosing the initial packet grid.
            unsigned confidence=2*probes+(!head && !tail);
            if (confidence>score) {
                best={&source,head+prefix,count,width,head,tail};
                score=confidence;
            }
        }
    }
    require(aligned,Error::truncated);
    require(score,Error::badSync);
    return best;
}

enum class Delivery { fresh,duplicate,gap };
struct History {
    std::array<uint8_t,stride> bytes{};
    bool valid{};
    Delivery check(Bytes packet) {
        Delivery result=Delivery::fresh;
        if (valid && (packet[3]&15)!=((bytes[3]+1)&15)) {
            if (std::equal(bytes.begin(),bytes.end(),packet.begin())) return Delivery::duplicate;
            result=Delivery::gap;
        }
        // Never retain a view into the read-ahead buffer.
        std::copy(packet.begin(),packet.end(),bytes.begin());
        valid=true;
        return result;
    }
};
unsigned id(Bytes packet) {
    require(packet.size()==stride && packet[0]==71,Error::badSync);
    return (packet[1]&31u)*256+packet[2];
}
Bytes payload(Bytes p) {
    require(!(p[1]&128) && !(p[3]&192),Error::unsupported);
    require(p[3]&48);
    const auto offset=p[3]&32?5u+p[4]:4u;
    if (!(p[3]&16)) {
        require(offset==stride && !(p[1]&64));
        return {};
    }
    require(offset<stride);
    return p.subspan(offset);
}
bool privateStream(Bytes p) {
    return p.size()>=9 && !p[0] && !p[1] && p[2]==1 && p[3]==189 && (p[6]&240)==128;
}
size_t pesLength(Bytes p) {
    require(p.size()>=6);
    auto n=p[4]*256u+p[5];
    require(n>=4,Error::unsupported);
    return 6+n;
}
void consume(Transport& out,Bytes pes,bool trim) {
    require(privateStream(pes) && pes.size()==pesLength(pes));
    auto offset=9u+pes[8];
    require(offset<pes.size());
    auto raw=pes.subspan(offset);
    bool used=false;
    while (!raw.empty()) {
        require(out.frames+out.skipped<1000000,Error::limit);
        auto unit=sync(raw);
        auto frame=parse(raw.subspan(unit.header,unit.length));
        if (trim && out.stream.empty() && !frame.independent) ++out.skipped;
        else {
            require(unit.total<=memoryLimit-out.stream.size(),Error::limit);
            out.stream.insert(out.stream.end(),raw.begin(),raw.begin()+unit.total);
            ++out.frames;
            used=true;
        }
        raw=raw.subspan(unit.total);
    }
    out.pes+=used;
}

// Programme-specific information (PSI). A section may share a packet
// with other sections, cross packet boundaries, or appear repeatedly.
unsigned word(Bytes bytes,size_t at) {
    require(at+2<=bytes.size());
    return (unsigned(bytes[at])<<8)+bytes[at+1];
}
bool goodSection(Bytes bytes) {
    // CRC-32/MPEG-2, MSB first, no final complement. The residue
    // includes the transmitted checksum and must be zero.
    uint32_t crc=0xffffffffu;
    for (auto byte:bytes) {
        crc^=uint32_t(byte)<<24;
        for (unsigned i=0;i<8;++i) crc=(crc<<1)^((crc>>31)?0x04c11db7u:0u);
    }
    return !crc;
}
struct Sections {
    Buffer partial;
    History last;
    // Ignore a partial first section. After a gap, only trust a fresh
    // pointer_field. Never scan through a damaged section for a table ID.
    void feed(Bytes p,uint64_t& errors,auto accept) {
        try {
            auto data=payload(p);
            if ((p[3]&32) && p[4] && (p[5]&128)) {
                partial.clear();
                last={};
            }
            if (data.empty()) return;
            auto delivery=last.check(p);
            if (delivery==Delivery::duplicate) return;
            if (delivery==Delivery::gap) {
                partial.clear();
                ++errors;
            }
            auto append=[&](Bytes part) {
                auto take=[&](size_t target) {
                    const auto n=std::min(part.size(),target-partial.size());
                    partial.insert(partial.end(),part.begin(),part.begin()+n);
                    part=part.subspan(n);
                };
                if (partial.size()<3) take(3);
                if (partial.size()>=3) {
                    const auto length=word(partial,1)&4095;
                    require(length>=9 && length<=1021);
                    take(3+length);
                    if (partial.size()==3+length) {
                        try {
                            require((partial[1]&240)==176 && (partial[5]&192)==192);
                            require(partial[6]<=partial[7] && goodSection(partial));
                            if (partial[5]&1) accept(Bytes(partial).first(length-1));
                        } catch (Error error) {
                            if (error==Error::limit) throw;
                            ++errors;
                        }
                        partial.clear();
                    }
                }
                return part;
            };
            if (p[1]&64) {
                const auto pointer=data.front();
                data=data.subspan(1);
                require(pointer<data.size());
                if (!partial.empty()) {
                    append(data.first(pointer));
                    if (!partial.empty()) {++errors;partial.clear();}
                }
                data=data.subspan(pointer);
                while (!data.empty() && data.front()!=255) data=append(data);
            } else if (!partial.empty()) append(data);
        } catch (Error error) {
            if (error==Error::limit) throw;
            partial.clear();
            last={};
            ++errors;
        }
    }
};

struct Association {
    std::map<unsigned,Buffer> sections;
    unsigned transport{},version{},last{};
    void accept(Bytes s,TransportMap& result) {
        require(s[0]==0 && s.size()%4==0);
        for (size_t i=8;i<s.size();i+=4) {
            const auto pid=word(s,i+2)&8191;
            require((s[i+2]&224)==224 && pid>=16 && pid<nullId);
        }
        // Never assemble a PAT from different versions. A new version
        // with identical routing may repeat after a complete table.
        if (!result.patComplete && version!=s[5]) sections.clear();
        if (sections.empty()) {
            transport=word(s,3);
            version=s[5];
            last=s[7];
        }
        auto [it,inserted]=sections.try_emplace(s[6],s.begin()+8,s.end());
        if (transport!=word(s,3) || last!=s[7] ||
            (!inserted && !std::equal(s.begin()+8,s.end(),it->second.begin(),it->second.end())))
            result.mappingChanged=true;
        result.patComplete=sections.size()==last+1;
    }
};

void descriptors(Bytes bytes,TransportService* stream) {
    while (!bytes.empty()) {
        require(bytes.size()>=2 && bytes[1]<=bytes.size()-2);
        const unsigned tag=bytes[0];
        auto value=bytes.subspan(2,bytes[1]);
        bytes=bytes.subspan(2+bytes[1]);
        if (!stream) continue;
        if (tag==0x0a) {
            require(!value.empty() && value.size()%4==0);
            for (size_t i=0;i<value.size();i+=4) {
                std::string code;
                for (unsigned c:value.subspan(i,3)) {
                    if (c>='A' && c<='Z') c+='a'-'A';
                    require(c>='a' && c<='z');
                    code+=char(c);
                }
                stream->languages.push_back({code,value[i+3]});
            }
        } else if (tag==5) {
            require(value.size()>=4);
            if (std::equal(value.begin(),value.begin()+4,"AC-4")) stream->registration=true;
        } else if (tag==0x7f) {
            require(!value.empty());
            if (value[0]==0x15) {
                // Only identify the extension. Check the declared extent
                // of the optional configuration and TOC without using them.
                require(value.size()>=2);
                const size_t at=2+((value[1]>>7)&1);
                require(value.size()>=at);
                if (value[1]&64) require(at<value.size() && value[at]<value.size()-at);
                stream->descriptor=true;
            }
        }
    }
}

std::vector<TransportService> programMap(Bytes section,unsigned pid,const TransportMap& result) {
    require(section[0]==2 && !section[6] && !section[7] && section.size()>=12);
    require((section[8]&224)==224 && (section[10]&240)==240);
    const unsigned common=word(section,10)&4095;
    require(12+common<=section.size());
    descriptors(section.subspan(12,common),nullptr);
    auto list=section.subspan(12+common);
    std::vector<TransportService> streams;
    std::set<unsigned> seen;
    while (!list.empty()) {
        require(list.size()>=5 && (list[1]&224)==224 && (list[3]&240)==240);
        const auto elementary=word(list,1)&8191;
        const auto count=word(list,3)&4095;
        require(elementary>=16 && elementary<nullId && elementary!=pid && seen.insert(elementary).second);
        require(count<=list.size()-5);
        TransportService entry;
        entry.program=word(section,3);
        entry.pmtPid=pid;
        entry.pid=elementary;
        // Stream type 0x06 carries private PES. The payload can confirm
        // this association even if an AC-4 descriptor was omitted.
        const bool privatePES=list[0]==6;
        descriptors(list.subspan(5,count),privatePES?&entry:nullptr);
        if (privatePES) {
            entry.payload=std::binary_search(result.candidates.begin(),result.candidates.end(),entry.pid);
            if (entry.payload || entry.registration || entry.descriptor)
                streams.push_back(std::move(entry));
        }
        list=list.subspan(5+count);
    }
    return streams;
}

TransportMap scan(Packets packets,Association* pat=nullptr) {
    TransportMap result;
    result.packetSize=packets.width;
    result.head=packets.head;
    result.tail=packets.tail;
    Sections sections;
    struct Prefix { Buffer bytes; History last; };
    std::map<unsigned,Prefix> first;
    std::set<unsigned> list;
    while (packets.remaining) {
        auto p=packets.next();
        const auto pid=id(p);
        if (!pid && pat)
            sections.feed(p,result.psiErrors,[&](Bytes section){pat->accept(section,result);});
        if (!pid || pid==nullId || list.contains(pid)) continue;
        if ((p[1]&128) || (p[3]&192) || !(p[3]&48)) {
            first.erase(pid);
            continue;
        }
        if (p[1]&64) first[pid]={};
        auto it=first.find(pid);
        if (it==first.end()) continue;
        auto& [prefix,last]=it->second;
        Bytes part;
        try { part=payload(p); }
        catch (Error) {first.erase(it);continue;}
        if (part.empty()) continue;
        auto delivery=last.check(p);
        if (delivery==Delivery::duplicate) continue;
        if (delivery==Delivery::gap) {first.erase(it);continue;}
        auto take=std::min<size_t>(266-prefix.size(),part.size());
        prefix.insert(prefix.end(),part.begin(),part.begin()+take);
        if (prefix.size()<9) continue;
        if (privateStream(prefix)) {
            const auto start=9u+prefix[8];
            if (prefix.size()<start+2) continue;
            if (prefix[start]==172 && (prefix[start+1]&254)==64) list.insert(pid);
        }
        first.erase(it);
    }
    result.candidates.assign(list.begin(),list.end());
    return result;
}

TransportMap mapCapture(Source source,bool trim) {
    auto packets=boundaries(source,trim);
    Association pat;
    auto result=scan(packets,&pat);
    if (!result.patComplete || result.mappingChanged) return result;
    std::map<unsigned,unsigned> programs;
    std::map<unsigned,Sections> tables;
    for (const auto& [_,body]:pat.sections) {
        for (size_t i=0;i<body.size();i+=4) {
            const unsigned program=word(body,i),pid=word(body,i+2)&8191;
            if (!program) continue; // network information
            if (!programs.emplace(program,pid).second) {
                ++result.psiErrors;
                result.patComplete=false;
                return result;
            }
            tables.try_emplace(pid);
        }
    }
    // A PMT may precede the first complete PAT in a capture. Use a
    // second pass over the same packets, only for the signalled PIDs.
    std::map<unsigned,std::vector<TransportService>> services;
    size_t rows=0,languages=0;
    while (packets.remaining) {
        auto p=packets.next();
        const auto pid=id(p);
        auto it=tables.find(pid);
        if (it==tables.end()) continue;
        it->second.feed(p,result.psiErrors,[&](Bytes section) {
            const auto program=word(section,3);
            auto link=programs.find(program);
            require(link!=programs.end() && link->second==pid);
            auto streams=programMap(section,pid,result);
            const auto [entry,inserted]=services.try_emplace(program,std::move(streams));
            if (inserted) {
                rows+=entry->second.size();
                for (auto& stream:entry->second) languages+=stream.languages.size();
                require(rows<=16384 && languages<=65536,Error::limit);
            } else if (entry->second!=streams) result.mappingChanged=true;
        });
        if (result.mappingChanged) return result;
    }
    for (auto& [_,streams]:services)
        for (auto& service:streams) result.services.push_back(std::move(service));
    return result;
}

Transport extract(Source source,unsigned pid,bool trim) {
    require(pid && pid<nullId);
    Transport out;
    auto packets=boundaries(source,trim);
    out.pid=pid;
    out.packetSize=packets.width;
    out.head=packets.head;
    out.tail=packets.tail;
    History last;
    Buffer pes;
    bool started=false,leading=false;
    while (packets.remaining) {
        auto packet=packets.next();
        if (id(packet)!=pid) continue;
        auto bytes=payload(packet);
        if (bytes.empty()) continue;
        auto delivery=last.check(packet);
        if (delivery==Delivery::duplicate) {++out.duplicates;continue;}
        require(delivery!=Delivery::gap,Error::badSync);
        if (packet[1]&64) {
            require(pes.empty(),Error::truncated);
            started=true;
        } else if (!started && trim) {
            leading=true;
            continue;
        } else require(!pes.empty(),Error::badSync);
        require(bytes.size()<=131072-pes.size(),Error::limit);
        pes.insert(pes.end(),bytes.begin(),bytes.end());
        if (pes.size()<6) continue;
        const auto expected=pesLength(pes);
        require(pes.size()<=expected);
        if (pes.size()==expected) {
            consume(out,pes,trim);
            pes.clear();
        }
    }
    require(trim || pes.empty(),Error::truncated);
    out.fragments=unsigned(leading)+!pes.empty();
    require(out.frames,Error::container);
    return out;
}
}

std::vector<unsigned> transportCandidates(Bytes stream,bool trim) {
    Source source(stream);
    return scan(boundaries(source,trim)).candidates;
}
TransportMap transportMap(Bytes stream,bool trim) {
    return mapCapture(Source(stream),trim);
}
TransportMap transportMapReader(const VAC4Reader& reader,bool trim) {
    return mapCapture(Source(reader),trim);
}
Transport transportExtract(Bytes stream,unsigned pid,bool trim) {
    return extract(Source(stream),pid,trim);
}
Transport transportExtractReader(const VAC4Reader& reader,unsigned pid,bool trim) {
    return extract(Source(reader),pid,trim);
}
}
