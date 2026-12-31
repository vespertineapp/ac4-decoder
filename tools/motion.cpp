// Reproduce the centre-to-height test in docs/measurements.md.
// Capture columns are specific to this scene. Inputs are float32 at 48 kHz.
#include <vespertine_ac4.h>
#include "input.hpp"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <stdexcept>

namespace {
constexpr unsigned length = 30720;
void check(VAC4Status result) {
    if (result != VAC4_OK) throw std::runtime_error(vac4_status_message(result));
}

void compare(ac4::Bytes input, unsigned width, const char* capture) {
    std::vector<float> ref(length * width), pcm(ref.size());
    std::ifstream file(capture, std::ios::binary);
    if (!file.read(reinterpret_cast<char*>(ref.data()), ref.size() * sizeof(float)) ||
        file.peek() != EOF) throw std::runtime_error("Unexpected capture size.");
    for (auto x : ref) if (!std::isfinite(x)) throw std::runtime_error("Nonfinite capture.");
    for (unsigned law : {0u, unsigned(VAC4_LINEAR_POWER)}) {
        VAC4Options options{0, width, law, 0};
        VAC4Decoder* decoder{};
        check(vac4_open(input.data(), input.size(), ".build", &options, &decoder));
        std::unique_ptr<VAC4Decoder, decltype(&vac4_close)> owner(decoder, vac4_close);
        VAC4Info info{};
        check(vac4_describe(decoder, &info));
        if (info.frames != length || info.channels != width || info.sample_rate != 48000)
            throw std::runtime_error("Unexpected output format.");
        size_t frames{};
        check(vac4_decode_block(decoder, pcm.data(), pcm.size(), &frames));
        if (frames != length) throw std::runtime_error("Short decode.");

        unsigned first = length, last = 0;
        double error = 0, power = 0, localLFE = 0, referenceLFE = 0;
        for (unsigned frame = 0; frame < length; ++frame) {
            const auto at = frame * width;
            if (pcm[at + 2]) last = frame;
            if (pcm[at + width - 1] && first == length) first = frame;
            localLFE += std::pow(double(pcm[at + 3]), 2);
            referenceLFE += std::pow(double(ref[at + 3]), 2);
            if (frame < 15360 || frame >= 16384) continue;
            for (unsigned lane : {2u, width - 1}) {
                const double x = pcm[at + lane];
                const double y = ref[at + (lane == 2 ? 2 : 11)] * 0.5;
                error += (x - y) * (x - y);
                power += y * y;
            }
        }
        if (!power || !referenceLFE) throw std::runtime_error("Missing test signal.");
        std::printf("%u\t%s\t%u\t%u\t%.6f\t%.8f\n", width,
                    law ? "linear-power" : "linear-gain", first, last,
                    10 * std::log10(error / power), std::sqrt(localLFE / referenceLFE));
    }
}
}

int main(int argc, char** argv) try {
    if (argc != 4) {
        std::fprintf(stderr, "usage: motion SCENE.ac4 CAPTURE12.f32 CAPTURE16.f32\n");
        return 2;
    }
    auto input = ac4::cli::readInput(argv[1]);
    std::puts("channels\tfade\tfirst_in\tlast_out\tunity_dB\tstationary_lfe_ratio");
    compare(input, 12, argv[2]);
    compare(input, 16, argv[3]);
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
} catch (ac4::Error) {
    std::fprintf(stderr, "Unable to read scene.\n");
    return 1;
}
