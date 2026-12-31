// Compare the public fast seek to exact playback on a single indexed source.
// Input is a local MP4 or a sync stream, after TS extraction where necessary.
#include <vespertine_ac4.h>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;
constexpr unsigned count = 4096;

void check(VAC4Status status) {
    if (status != VAC4_OK) throw std::runtime_error(vac4_status_message(status));
}

uint32_t number(std::string_view s) {
    uint32_t n{};
    auto [end, error] = std::from_chars(s.data(), s.data() + s.size(), n);
    if (error != std::errc{} || end != s.data() + s.size())
        throw std::runtime_error("Expected a decimal integer.");
    return n;
}

void exact(VAC4Decoder* decoder, uint64_t pos, std::vector<float>& samples) {
    check(vac4_seek(decoder, pos));
    size_t got{};
    check(vac4_decode_block(decoder, samples.data(), samples.size(), &got));
    if (got != count) throw std::runtime_error("Short exact read.");
}

void measure(VAC4Decoder* decoder) {
    VAC4Info info{};
    check(vac4_describe(decoder, &info));
    if (info.frames < count) throw std::runtime_error("Need at least 4096 sample frames.");
    std::vector<float> reference(info.channels * count), output(reference.size());
    std::puts("sample\trequested\tsettled\tms\tsignal_energy\terror_energy\tpeak_abs");
    for (unsigned part = 1; part <= 3; ++part) {
        const auto pos = (info.frames - count) * part / 3;
        exact(decoder, pos, reference);
        for (unsigned n : {0, 2, 4, 8, 12, 16, 24, 32, 48, 64}) {
            VAC4SeekResult cut{};
            const auto start = Clock::now();
            check(vac4_seek_fast(decoder, pos, n, &cut));
            const double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
            size_t got{};
            check(vac4_read_ready(decoder, output.data(), output.size(), &got));
            if (!cut.approximate || got != count) throw std::runtime_error("Invalid seek result.");
            double signal = 0, error = 0, peak = 0;
            for (size_t k = 0; k < output.size(); ++k) {
                double diff = double(output[k]) - reference[k];
                signal += double(reference[k]) * reference[k];
                error += diff * diff;
                peak = std::max(peak, std::abs(diff));
            }
            std::printf("%llu\t%u\t%u\t%.4f\t%.10g\t%.10g\t%.10g\n",
                        (unsigned long long)pos, n, cut.settling_frames, ms, signal, error, peak);
        }
        exact(decoder, pos, output);
        if (output != reference) throw std::runtime_error("Exact replay changed after fast seeks.");
    }
}
}

int main(int argc, char** argv) try {
    if (argc != 6) {
        std::fprintf(stderr, "usage: seek INPUT TABLES PRESENTATION RENDER_CHANNELS FLAGS\n");
        return 2;
    }
    std::ifstream file(argv[1], std::ios::binary | std::ios::ate);
    auto bytes = file.tellg();
    if (bytes <= 0 || bytes > 256 * 1024 * 1024) throw std::runtime_error("Invalid source size.");
    std::vector<uint8_t> input(static_cast<size_t>(bytes));
    if (!file.seekg(0).read(reinterpret_cast<char*>(input.data()), bytes))
        throw std::runtime_error("Input read failed.");
    VAC4Options options{number(argv[3]), number(argv[4]), number(argv[5]), 0};
    VAC4Decoder* decoder{};
    check(vac4_open(input.data(), input.size(), argv[2], &options, &decoder));
    std::unique_ptr<VAC4Decoder, decltype(&vac4_close)> owner(decoder, vac4_close);
    measure(owner.get());
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
