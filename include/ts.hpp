#pragma once
#include "ac4.hpp"
namespace ac4 {
// Diagnostic view of one PID, in transport order. Never infer an audio
// service or a presentation from a PID or from a sync prefix alone.
struct Transport {
    std::vector<uint8_t> stream;
    unsigned pes{},frames{},duplicates{},skipped{},fragments{},head{},tail{};
};
std::vector<unsigned> transportCandidates(Bytes,bool trimEdges=false);
Transport transportExtract(Bytes,unsigned pid,bool trimEdges=false);
}
