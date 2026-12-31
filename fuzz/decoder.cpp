#include "vespertine_ac4.h"
#include <array>
#include <cmath>
#include <cstdlib>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data,size_t size) {
    if (!size || size>65536) return 0;
    const char* path=std::getenv("AC4_TABLES");
    if (!path) path=".build";
    for (unsigned channels:{0u,12u}) {
        VAC4Options opts{};
        opts.render_channels=channels;
        VAC4Decoder* d=nullptr;
        auto rc=vac4_open(data,size,path,&opts,&d);
        if (rc==VAC4_TABLES) std::abort(); // Catch a missing harness prerequisite.
        if (rc!=VAC4_OK) continue;
        VAC4Info info{};
        if (vac4_describe(d,&info)!=VAC4_OK || !info.channels || info.channels>24) std::abort();
        std::array<float,24*512> output{};
        size_t count{};
        auto read=[&] {
            auto result=vac4_decode_block(d,output.data(),info.channels*512,&count);
            if (result==VAC4_OK) {
                if (!count || count>512) std::abort();
                for (auto sample:output) if (!std::isfinite(sample)) std::abort();
            }
        };
        read();
        VAC4SeekResult seek{};
        if (vac4_seek_fast(d,info.frames/2,4,&seek)==VAC4_OK) read();
        vac4_reset(d);
        read();
        vac4_close(d);
    }
    return 0;
}
