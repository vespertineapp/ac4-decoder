// Timing probe for spectral-tests/long_stream.py --continuous, run at the project root.
#include <vespertine_ac4.h>
#include <array>
#include <chrono>
#include <cstdio>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

struct Source {
    int fd;
    size_t calls{}, bytes{};
    static size_t read(void* ctx, uint64_t offset, uint8_t* dst, size_t n) {
        auto& s = *static_cast<Source*>(ctx);
        auto k = pread(s.fd, dst, n, offset);
        if (k < 0) return 0;
        ++s.calls;
        s.bytes += k;
        return k;
    }
};

using Clock = std::chrono::steady_clock;
static double ms(Clock::time_point from) {
    return std::chrono::duration<double, std::milli>(Clock::now() - from).count();
}

static bool measure(VAC4Decoder* d, Source& source, Clock::time_point opened) {
    VAC4Info info{};
    if (vac4_describe(d, &info) != VAC4_OK || info.channels != 1) return false;
    std::printf("open %.3f ms, samples %llu, index bytes %zu\n",
                ms(opened), (unsigned long long)info.frames, source.bytes);
    std::array<float, 1000> block{};
    for (auto pos : {518398000ull, 101ull, 259199989ull, 518398000ull}) {
        const auto before = source.calls;
        const auto start = Clock::now();
        VAC4SeekResult seek{};
        size_t got{};
        if (vac4_seek_fast(d, pos, VAC4_DEFAULT_PREROLL, &seek) != VAC4_OK ||
            !seek.approximate ||
            vac4_read_ready(d, block.data(), block.size(), &got) != VAC4_OK ||
            got != block.size()) return false;
        std::printf("approximate position %llu settling %u calls %zu ms %.3f\n",
                    pos, seek.settling_frames, source.calls - before, ms(start));
    }
    rusage stats{};
    if (!getrusage(RUSAGE_SELF, &stats)) {
#ifdef __APPLE__
        std::printf("peak RSS %ld bytes\n", stats.ru_maxrss);
#else
        std::printf("peak RSS %ld KiB\n", stats.ru_maxrss);
#endif
    }
    return true;
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    auto* file = std::fopen(argv[1], "rb");
    if (!file) return 1;
    Source source{fileno(file)};
    VAC4Reader reader{};
    struct stat st{};
    if (fstat(source.fd, &st) || st.st_size <= 0) {
        std::fclose(file);
        return 1;
    }
    reader.context = &source;
    reader.read_at = Source::read;
    reader.size = st.st_size;
    VAC4Decoder* decoder{};
    auto start = Clock::now();
    bool ok = vac4_open_reader(&reader, ".build", nullptr, &decoder) == VAC4_OK &&
              measure(decoder, source, start);
    vac4_close(decoder);
    std::fclose(file);
    return ok ? 0 : 1;
}
