#include "check.hpp"
#include "pcm_ring.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <thread>
using namespace test;
TEST(block_boundaries_and_underflow) {
    rejects([]{PcmRing queue(0,16);});
    rejects([]{PcmRing queue(129,16);});
    rejects([]{PcmRing queue(12,600);});
    rejects([]{PcmRing queue(1,0);});
    rejects([]{PcmRing queue(128,1u<<25);});
    for (unsigned width:{1,2,6,12,16,24,128}) {
        PcmRing queue(width,8);
        std::vector<float> a(12*width),out(12*width,77);
        for (unsigned i=0;i<a.size();++i) a[i]=i+1;
        CHECK(!queue.process(out));
        CHECK(std::all_of(out.begin(),out.end(),[](float x){return !x;}));
        CHECK(queue.offer(a)==8);
        CHECK(!queue.offer(a));
        if (width>1) CHECK(!queue.process(std::span(out).first(1)));
        CHECK(queue.process(std::span(out).first(5*width))==5);
        CHECK(queue.offer(std::span(a).subspan(8*width))==4);
        CHECK(queue.process(std::span(out).subspan(5*width))==7);
        CHECK(out==a);
        CHECK(queue.offer(std::span(a).first(width))==1);
        CHECK(queue.process(out)==1);
        CHECK(std::equal(a.begin(),a.begin()+width,out.begin()));
        CHECK(std::all_of(out.begin()+width,out.end(),[](float x){return !x;}));
    }
}
TEST(one_writer_one_reader) {
    constexpr unsigned length=1000003,width=12;
    PcmRing queue(width,1024);
    std::atomic<bool> failed{};
    std::thread writer([&]{
        std::array<float,137*width> x;
        for (unsigned start=0;start<length && !failed.load();) {
            unsigned n=std::min(137u,length-start);
            for (unsigned j=0;j<n*width;++j) x[j]=start*width+j+1;
            auto count=queue.offer(std::span(x).first(n*width));
            start+=count;
            if (!count) std::this_thread::yield();
        }
    });
    std::array<float,223*width> y;
    for (unsigned start=0;start<length && !failed.load();) {
        auto n=queue.process(y);
        for (unsigned i=0;i<y.size();++i) if (y[i]!=(i<n*width?start*width+i+1:0)) {
            failed=true;
            break;
        }
        start+=n;
        if (!n) std::this_thread::yield();
    }
    writer.join();
    CHECK(!failed.load());
    CHECK(!queue.process(y));
}
