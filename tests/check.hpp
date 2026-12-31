#pragma once
#include "ac4.hpp"
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <string>
#include <utility>

namespace test {
using namespace ac4;
using Data = std::vector<uint8_t>;
using Case = std::pair<const char*, void(*)()>;
inline std::vector<Case>& cases() { static std::vector<Case> suite; return suite; }
#define TEST(name) static void name(); [[maybe_unused]] static int name##_test = \
    (test::cases().emplace_back(#name, name), 0); static void name()
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error( \
    std::string(__FILE__) + " line " + std::to_string(__LINE__) + " failed " #expr); } while (0)
template<class F> void rejects(F f, std::optional<Error> code = {}) {
    try { f(); } catch (Error e) { if (code) CHECK(e == *code); return; }
    throw std::runtime_error("expected rejection");
}

struct Writer {
    Data data;
    unsigned count{};
    void put(unsigned n, unsigned v) {
        CHECK(n <= 32 && (n == 32 || v < (1u << n)));
        while (n) {
            if (count % 8 == 0) data.push_back(0);
            data.back() |= ((v >> --n) & 1u) << (7 - count++ % 8);
        }
    }
    void variable(unsigned n, unsigned v, bool more = false) {
        if (v >> n) variable(n, (v >> n) - 1, true);
        put(n, v & ((1u << n) - 1));
        put(1, more);
    }
    void extended(unsigned n, unsigned v, unsigned width = 2) {
        unsigned mask = (1u << n) - 1;
        put(n, v < mask ? v : mask);
        if (v >= mask) variable(width, v - mask);
    }
    void prefix(unsigned version, unsigned rate, unsigned seq, unsigned presentations,
                unsigned fill = 0, bool fs = true, int wait = -1, bool intra = true) {
        extended(2, version); put(10, seq);
        put(1, wait >= 0);
        if (wait >= 0) put(3, wait);
        if (wait > 0) put(2, 2);
        put(1, fs); put(4, rate); put(1, intra);
        put(1, presentations == 1);
        if (presentations != 1) put(1, presentations > 1);
        if (presentations > 1) variable(2, presentations - 2);
        put(1, fill != 0);
        if (fill) extended(5, fill - 1, 3);
    }
    Data finish(std::vector<unsigned> sizes = {1}, unsigned fill = 0, unsigned tail = 0,
                bool explicitSizes = true) {
        put(2, sizes.size() < 4 ? sizes.size() : 0);
        if (sizes.size() >= 4) variable(2, unsigned(sizes.size()-4));
        if (sizes.size() == 1) put(1, explicitSizes);
        if (explicitSizes) for (unsigned size : sizes) {
            put(1, size >= 1024); put(10, size % 1024);
            if (size >= 1024) variable(2, size >> 10);
        }
        data.insert(data.end(), fill, 0x72);
        for (unsigned size : sizes) data.insert(data.end(), size, 0xa5);
        data.insert(data.end(), tail, 0x39);
        return data;
    }
};
inline Data bare(unsigned rate = 13, unsigned seq = 0, bool fs = true, int wait = -1) {
    Writer w;
    w.prefix(0, rate, seq, 0, 0, fs, wait);
    return w.finish();
}
}
