#pragma once
#include "toc.hpp"
#include "vespertine_ac4.h"

namespace ac4::detail {
struct PacketLocation {
    uint64_t offset{};
    uint32_t size{};
    bool crc{},extended{};
};

// A bounded iterator shared by playback and the table-free catalogue.
// The raw and demuxed readers stop at the first TOC when only inspecting.
class PacketReader {
    const VAC4Reader& r;
    uint64_t offset{};
    unsigned tags{},index{};
public:
    explicit PacketReader(const VAC4Reader& reader):r(reader) {}
    void fetch(uint64_t at,std::span<uint8_t> dest) const {
        require(at<=r.size && dest.size()<=r.size-at,Error::truncated);
        if (r.read_at(r.context,at,dest.data(),dest.size())!=dest.size()) throw VAC4_IO;
    }
    std::optional<PacketLocation> next();
    Bytes payload(PacketLocation packet,std::vector<uint8_t>& storage) const;
    Frame toc(uint64_t offset,unsigned size) const;
};
VAC4Status validateReader(const VAC4Reader* reader,VAC4Input input);
}
