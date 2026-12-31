#include "wave.hpp"
#include "input.hpp"
#include "mix.hpp"
#include "pcm.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <stdexcept>
#include <utility>

namespace ac4::cli {
namespace {
using detail::require;

// WAVEFORMATEXTENSIBLE orders channels by ascending bits of dwChannelMask.
// Keep the native columns and use an unspecified mask for wider rooms.
unsigned maskBit(Anchor speaker) {
    using enum Anchor;
    switch (speaker) {
        case Left: return 1;
        case Right: return 2;
        case Center: return 4;
        case Lfe: return 8;
        case BackLeft: return 16;
        case BackRight: return 32;
        case BackCenter: return 256;
        case SideLeft: return 512;
        case SideRight: return 1024;
        case TopCenter: return 2048;
        case TopFrontLeft: return 4096;
        case TopFrontCenter: return 8192;
        case TopFrontRight: return 16384;
        case TopBackLeft: return 32768;
        case TopBackCenter: return 65536;
        case TopBackRight: return 131072;
        default: return 0;
    }
}

struct Order {
    unsigned mask{};
    std::vector<unsigned> columns;
    explicit Order(Timeline& stream,unsigned layout):columns(stream.channelCount()) {
        std::iota(columns.begin(),columns.end(),0u);
        std::vector<unsigned> bits;
        if (layout==2) bits={1,2};
        else if (layout) {
            for (auto id:renderOrder(layout)) bits.push_back(maskBit(id));
        } else if (auto mode=stream.channelMode()) {
            detail::ChannelOrder order(*mode);
            for (unsigned i=0;i<order.size;++i) bits.push_back(maskBit(order.speakers[i]));
        }
        require(bits.size()==columns.size(),Error::unsupported);
        for (auto bit:bits) {
            if (!bit || (mask&bit)) {mask=0;return;}
            mask|=bit;
        }
        std::sort(columns.begin(),columns.end(),[&](auto a,auto b){return bits[a]<bits[b];});
    }
};

void writeBytes(int fd,const void* data,size_t n) {
    auto bytes=static_cast<const uint8_t*>(data);
    while (n) {
        auto actual=write(fd,bytes,n);
        if (actual<=0) throw std::runtime_error("Cannot write output. Check available space.");
        bytes+=actual;
        n-=size_t(actual);
    }
}

void header(int fd,unsigned hz,unsigned channels,unsigned mask,unsigned frames) {
    const auto size=frames*channels*4;
    auto id=[&](const char* s){writeBytes(fd,s,4);};
    auto u16=[&](uint16_t n){writeBytes(fd,&n,2);};
    auto u32=[&](uint32_t n){writeBytes(fd,&n,4);};
    id("RIFF"); u32(72+size); id("WAVE");
    id("fmt "); u32(40); u16(0xfffe); u16(channels); u32(hz);
    u32(hz*channels*4); u16(channels*4); u16(32);
    u16(22); u16(32); u32(mask);
    // KSDATAFORMAT_SUBTYPE_IEEE_FLOAT
    u32(3); u16(0); u16(0x10);
    const uint8_t tail[]={0x80,0,0,0xaa,0,0x38,0x9b,0x71};
    writeBytes(fd,tail,sizeof(tail));
    id("fact"); u32(4); u32(frames);
    id("data"); u32(size);
}
}

void wave(const char* path,Timeline& stream,uint64_t start,uint64_t frames,unsigned layout) {
    static_assert(std::endian::native==std::endian::little && sizeof(float)==4);
    const auto width=stream.channelCount();
    if (!frames || !width || frames>(UINT32_MAX-72)/(4*width))
        throw std::runtime_error("Output must fit RIFF WAV. Choose a shorter interval with --count.");
    const Order order(stream,layout);
    if (!order.mask) std::fprintf(stderr,"WAV speaker mask unavailable. Keeping native channel order.\n");
    File file{open(path,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600)};
    if (file.fd<0) throw std::runtime_error("Cannot create output. Choose a new file in a writable folder.");
    try {
        header(file.fd,stream.sampleRate(),width,order.mask,unsigned(frames));
        std::vector<float> block(width*4096);
        for (uint64_t at=0;at<frames;) {
            const auto count=unsigned(std::min<uint64_t>(4096,frames-at));
            auto chunk=stream.prepare(start+at,count);
            require(chunk.data().size()==count*width && !chunk.concealed());
            if (!layout) require(stream.channelMode().has_value(),Error::unsupported);
            for (unsigned i=0;i<count;++i) for (unsigned c=0;c<width;++c) {
                auto x=chunk.data()[i*width+order.columns[c]]*pcmUnit;
                require(std::isfinite(x));
                block[i*width+c]=x;
            }
            writeBytes(file.fd,block.data(),count*width*sizeof(float));
            at+=count;
        }
    } catch (...) {
        struct stat a{},b{};
        if (!fstat(file.fd,&a) && !lstat(path,&b) && a.st_dev==b.st_dev && a.st_ino==b.st_ino)
            unlink(path);
        throw;
    }
    if (close(std::exchange(file.fd,-1)))
        throw std::runtime_error("Failed to close WAV. Output may be incomplete.");
}
}
