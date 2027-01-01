#pragma once
#include "ac4.hpp"
#include "vespertine_ac4.h"
#include <string>
namespace ac4 {
// A clear private-stream prefix is a candidate. Map evidence, audio
// payload validation and AC-4 presentation selection are separate steps.
struct TransportLanguage {
    std::string code;
    unsigned audioType{};
    bool operator==(const TransportLanguage&) const = default;
};
struct TransportService {
    unsigned program{},pmtPid{},pid{};
    bool descriptor{},registration{},payload{};
    std::vector<TransportLanguage> languages;
    bool operator==(const TransportService&) const = default;
};
struct TransportMap {
    unsigned packetSize{},head{},tail{};
    uint64_t psiErrors{};
    bool patComplete{},mappingChanged{};
    std::vector<unsigned> candidates;
    std::vector<TransportService> services;
};
struct Transport {
    std::vector<uint8_t> stream;
    unsigned pes{},frames{},duplicates{},skipped{},fragments{},head{},tail{},packetSize{},pid{};
};
// A whole, stable, seekable capture. Only context, size and read_at
// are used. File-backed input is limited to 64 GiB. Selected sync
// frames still have the same 256 MiB limit as memory inputs.
TransportMap transportMapReader(const VAC4Reader&,bool trimEdges=false);
Transport transportExtractReader(const VAC4Reader&,unsigned pid,bool trimEdges=false);
TransportMap transportMap(Bytes,bool trimEdges=false);
std::vector<unsigned> transportCandidates(Bytes,bool trimEdges=false);
Transport transportExtract(Bytes,unsigned pid,bool trimEdges=false);
}
