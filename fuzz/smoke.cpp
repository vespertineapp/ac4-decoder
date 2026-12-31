#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <random>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t*,size_t);

int main(int argc,char** argv) {
    std::mt19937 random(103190);
    std::array<uint8_t,1024> bytes{};
    for (unsigned i=0;i<512;++i) {
        for (auto& b:bytes) b=uint8_t(random());
        LLVMFuzzerTestOneInput(bytes.data(),random()%bytes.size());
    }
    for (int i=1;i<argc;++i) {
        std::ifstream input(argv[i],std::ios::binary);
        if (!input) return 1;
        std::vector<uint8_t> seed(std::istreambuf_iterator<char>(input),{});
        if (seed.empty() || seed.size()>65536) return 1;
        LLVMFuzzerTestOneInput(seed.data(),seed.size());
        for (unsigned n=0;n<24;++n) {
            auto index=random()%seed.size();
            auto bit=uint8_t(1u<<(random()%8));
            seed[index]^=bit;
            LLVMFuzzerTestOneInput(seed.data(),seed.size());
            seed[index]^=bit;
        }
    }
}
