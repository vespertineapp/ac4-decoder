#include "timeline.hpp"
#include "pcm_ring.hpp"
#include <algorithm>
namespace ac4 {
unsigned PreparedPcm::process(std::span<float> out) noexcept {
    if (!channels || out.size()%channels || next>=pcm.size()) {
        std::fill(out.begin(),out.end(),0.f);
        return 0;
    }
    size_t count=std::min(pcm.size()-next,out.size());
    std::copy_n(pcm.data()+next,count,out.begin());
    std::fill(out.begin()+count,out.end(),0.f);
    next+=count;
    return unsigned(count/channels);
}
unsigned PcmRing::offer(std::span<const float> input) noexcept {
    if (input.empty() || input.size()%width) return 0;
    const auto tail=writeIndex.load(std::memory_order_relaxed);
    const auto used=tail-readIndex.load(std::memory_order_acquire);
    if (used>=capacity) return 0;
    const unsigned count=unsigned(std::min<size_t>(input.size()/width,capacity-used));
    const auto at=unsigned(tail)&(capacity-1);
    const auto front=std::min(count,capacity-at)*width;
    std::copy_n(input.begin(),front,data.data()+at*width);
    std::copy_n(input.begin()+front,count*width-front,data.data());
    writeIndex.store(tail+count,std::memory_order_release);
    return count;
}
unsigned PcmRing::process(std::span<float> output) noexcept {
    if (output.empty()) return 0;
    const auto head=readIndex.load(std::memory_order_relaxed);
    const auto used=writeIndex.load(std::memory_order_acquire)-head;
    if (!used || used>capacity || output.size()%width) {
        std::fill(output.begin(),output.end(),0.f);
        return 0;
    }
    const unsigned count=unsigned(std::min<size_t>(output.size()/width,used));
    const auto at=unsigned(head)&(capacity-1);
    const auto front=std::min(count,capacity-at)*width;
    std::copy_n(data.data()+at*width,front,output.begin());
    std::copy_n(data.data(),count*width-front,output.begin()+front);
    readIndex.store(head+count,std::memory_order_release);
    std::fill(output.begin()+count*width,output.end(),0.f);
    return count;
}
}
