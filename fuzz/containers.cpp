// Feed parser entry points independently so a failed sync check cannot
// mask coverage of the raw TOC, movie tables or transport path.
#include "movie.hpp"
#include "payload.hpp"
#include "recovery.hpp"
#include "ts.hpp"
#include <cstddef>
#include <cstdlib>
#include <cstring>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data,size_t size) {
    if (!size || size>1048576) return 0;
    ac4::Bytes bytes(data,size);
    auto attempt=[](auto operation) {
        try {operation();} catch (ac4::Error) {}
    };
    attempt([&] {ac4::parse(bytes);});
    attempt([&] {ac4::split(bytes);});
    attempt([&] {ac4::scanRaw(bytes);});
    attempt([&] {ac4::dac4(bytes);});
    attempt([&] {ac4::movie(bytes);});
    VAC4Reader r{};
    r.size=size;
    r.context=&bytes;
    r.read_at=[](void* ctx,uint64_t offset,uint8_t* out,size_t n) {
        auto input=*static_cast<const ac4::Bytes*>(ctx);
        if (offset>input.size() || n>input.size()-offset) std::abort();
        std::memcpy(out,input.data()+offset,n);
        return n;
    };
    for (auto kind:{VAC4_STREAM,VAC4_MP4}) {
        VAC4Track tracks[4]{};
        size_t count=0;
        auto status=vac4_catalogue(&r,kind,tracks,4,&count);
        if (status==VAC4_INTERNAL || count>512 || (status!=VAC4_OK && count)) std::abort();
    }
    attempt([&] {
        auto ids=ac4::transportMap(bytes,true).candidates;
        if (!ids.empty()) ac4::transportExtract(bytes,ids.front(),true);
    });
    return 0;
}
