#include "check.hpp"
int main() {
    unsigned failed = 0;
    for (const auto& [name, run] : test::cases()) {
        try { run(); std::printf("PASS %s\n", name); continue; }
        catch (ac4::Error e) { std::printf("FAIL %s error %d\n", name, int(e)); }
        catch (const std::exception& e) { std::printf("FAIL %s %s\n", name, e.what()); }
        ++failed;
    }
    std::printf("%zu cases, %u failed\n", test::cases().size(), failed);
    return failed ? 1 : 0;
}
