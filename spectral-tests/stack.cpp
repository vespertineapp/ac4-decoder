#include "check.hpp"
#include "vespertine_ac4.h"
#include <fstream>
#include <iterator>
#include <pthread.h>

using namespace test;
namespace {
struct Play {
    const char* path;
    unsigned render;
    bool done{};
};
// Open, prepare, read to the end and seek back, as a player's worker does.
void* play(void* context) {
    auto& p=*static_cast<Play*>(context);
    std::ifstream f(p.path,std::ios::binary);
    const Data data(std::istreambuf_iterator<char>(f),{});
    VAC4Options options{};
    options.render_channels=p.render;
    VAC4Decoder* d=nullptr;
    VAC4Info info{};
    if (vac4_open(data.data(),data.size(),".build",&options,&d)!=VAC4_OK) return nullptr;
    if (vac4_describe(d,&info)==VAC4_OK && vac4_prepare(d,1024)==VAC4_OK) {
        std::vector<float> out(1024*info.channels);
        size_t n=0;
        auto status=VAC4_OK;
        while (status==VAC4_OK) status=vac4_decode_block(d,out.data(),out.size(),&n);
        p.done=status==VAC4_END && vac4_seek(d,info.frames/2)==VAC4_OK &&
            vac4_decode_block(d,out.data(),out.size(),&n)==VAC4_OK;
    }
    vac4_close(d);
    return nullptr;
}
}
// macOS gives secondary threads 512 KiB and the host needs some of it.
// Overflow here ends the process.
TEST(small_thread_stack) {
    for (Play p:{Play{".build/seek-3",0},Play{".build/object-options-0",6},
                 Play{".build/object-options-0",12},Play{".build/object-options-0",16}}) {
        pthread_attr_t attributes;
        CHECK(!pthread_attr_init(&attributes));
#if defined(__SANITIZE_ADDRESS__)
        constexpr size_t size=2048*1024;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
        constexpr size_t size=2048*1024;
#else
        constexpr size_t size=160*1024;
#endif
#else
        constexpr size_t size=160*1024;
#endif
        CHECK(!pthread_attr_setstacksize(&attributes,size));
        pthread_t thread;
        CHECK(!pthread_create(&thread,&attributes,play,&p));
        CHECK(!pthread_join(thread,nullptr));
        pthread_attr_destroy(&attributes);
        CHECK(p.done);
    }
}
