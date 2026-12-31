#include "check.hpp"
#include "range.hpp"
#include <fstream>
using namespace test;
using namespace ac4::detail;

TEST(arithmetic_intervals) {
    std::ifstream f(".build/range-test",std::ios::binary);
    Data bytes(std::istreambuf_iterator<char>(f),{});
    std::ifstream input(".build/ssf",std::ios::binary);
    Data books(std::istreambuf_iterator<char>(input),{});
    Bits raw(books);
    std::array<unsigned,33> envelope,gain;
    for (auto* row:{&envelope,&gain}) for (auto& x:*row) x=raw.get(16);
    auto check=[&](Bytes data,bool exact) {
        Bits in(data);
        for (int group=0;group<7;++group) {
            const unsigned count=in.get(8), length=in.get(16);
            const auto pos=in.position();
            require(!exact || in.remaining()>=length+7,Error::truncated);
            Arithmetic code(in);
            for (unsigned i=0;i<count;++i) {
                const auto x=code.symbol(i%2 ? envelope : gain);
                if (exact) CHECK(x==(i*7+count)%32);
            }
            code.finish();
            if (exact) CHECK(in.position()==pos+length);
            auto mark=in.get(7);
            if (exact) CHECK(mark==87);
        }
    };
    check(bytes,true);
    for (size_t i=0;i<bytes.size();++i) rejects([&]{check(Bytes(bytes).first(i),true);});
    for (size_t bit=0;bit<bytes.size()*8;++bit) {
        auto data=bytes;
        data[bit/8]^=1<<(bit%8);
        try {check(data,false);} catch (Error) {}
    }
    unsigned s=18;
    for (unsigned n=0;n<512;++n) {
        Data data(n%256);
        for (auto& x:data) { s=1664525u*s+1013904223u; x=s>>24; }
        try {check(data,false);} catch (Error) {}
    }
}
