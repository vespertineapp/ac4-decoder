// Feed parser entry points independently so a failed sync check cannot
// mask coverage of the raw TOC, movie tables or transport path.
#include "movie.hpp"
#include "payload.hpp"
#include "recovery.hpp"
#include "ts.hpp"
#include <cstddef>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data,size_t size) {
    if (!size || size>1048576) return 0;
    const ac4::Bytes bytes(data,size);
    auto attempt=[](auto operation) {
        try {operation();} catch (ac4::Error) {}
    };
    attempt([&] {ac4::parse(bytes);});
    attempt([&] {ac4::split(bytes);});
    attempt([&] {ac4::scanRaw(bytes);});
    attempt([&] {ac4::dac4(bytes);});
    attempt([&] {ac4::movie(bytes);});
    attempt([&] {
        auto ids=ac4::transportCandidates(bytes,true);
        if (!ids.empty()) ac4::transportExtract(bytes,ids.front(),true);
    });
    return 0;
}
