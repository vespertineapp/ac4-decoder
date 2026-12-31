#include "ts.hpp"
#include "bits.hpp"
#include <algorithm>
#include <map>
#include <set>

namespace ac4 {
using detail::require;
namespace {
constexpr size_t stride=188;
constexpr unsigned nullId=8191;
using Buffer=std::vector<uint8_t>;

Bytes boundaries(Bytes file,bool trim,Transport& result) {
    require(file.size()<=256u<<20,Error::limit);
    require(file.size()>=stride,Error::truncated);
    if (trim) {
        // A bounded alignment probe at a capture boundary. Never scan
        // past a missing packet in the middle of the selected sequence.
        const size_t probes=std::min<size_t>(5,file.size()/stride);
        size_t offset=0;
        for (;offset<stride;++offset) {
            size_t i=0;
            for (;i<probes;++i) {
                const auto at=offset+stride*i;
                if (at>=file.size() || file[at]!=71) break;
            }
            if (i==probes) break;
        }
        require(offset<stride,Error::badSync);
        result.head=unsigned(offset);
        file=file.subspan(offset);
        result.tail=unsigned(file.size()%stride);
        file=file.first(file.size()-result.tail);
    }
    require(file.size() && file.size()%stride==0,Error::truncated);
    return file;
}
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
            out.stream.insert(out.stream.end(),raw.begin(),raw.begin()+unit.total);
            ++out.frames;
            used=true;
        }
        raw=raw.subspan(unit.total);
    }
    out.pes+=used;
}
}
std::vector<unsigned> transportCandidates(Bytes stream,bool trim) {
    Transport edge;
    auto data=boundaries(stream,trim,edge);
    std::map<unsigned,Buffer> first;
    std::set<unsigned> list;
    while (!data.empty()) {
        auto p=data.first(stride);
        data=data.subspan(stride);
        const auto pid=id(p);
        if (!pid || pid==nullId || list.contains(pid)) continue;
        if ((p[1]&128) || (p[3]&192) || !(p[3]&48)) {
            first.erase(pid);
            continue;
        }
        if (p[1]&64) first[pid].clear();
        auto it=first.find(pid);
        if (it==first.end()) continue;
        auto& prefix=it->second;
        auto part=payload(p);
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
    return {list.begin(),list.end()};
}

Transport transportExtract(Bytes stream,unsigned pid,bool trim) {
    require(pid && pid<nullId);
    Transport out;
    auto data=boundaries(stream,trim,out);
    Bytes last;
    Buffer pes;
    bool started=false,leading=false;
    while (!data.empty()) {
        auto packet=data.first(stride);
        data=data.subspan(stride);
        if (id(packet)!=pid) continue;
        auto bytes=payload(packet);
        if (bytes.empty()) continue;
        if (!last.empty()) {
            if (std::equal(last.begin(),last.end(),packet.begin())) {
                ++out.duplicates;
                continue;
            }
            require((packet[3]&15)==((last[3]+1)&15),Error::badSync);
        }
        last=packet;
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
