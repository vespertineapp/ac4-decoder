#include "targets.hpp"
#include <cmath>
#include <limits>
namespace ac4 {
using detail::require;
namespace {
bool matches(const Target& target,Device device) {
    require(unsigned(device)<4);
    return target.devices&(8u>>unsigned(device));
}
}
unsigned TargetPlan::select(Device device) const {
    std::optional<unsigned> found;
    for (unsigned i=0;i<targets.size();++i) if (matches(targets[i],device)) {
        require(!found,Error::unsupported);
        found=i;
    }
    require(found.has_value(),Error::unsupported);
    return *found;
}
double TargetPlan::gain(Device device) const {
    auto lookup=[&](Device d)->std::optional<double> {
        std::optional<double> result;
        for (auto& t:targets) if (matches(t,d) && t.correction) {
            require(!result || *result==*t.correction,Error::unsupported);
            result=*t.correction;
        }
        return result;
    };
    auto value=lookup(device);
    if (!value && device!=Device::portable) {
        value=lookup(device==Device::surround?Device::height:Device::surround);
        if (!value) value=lookup(device==Device::stereo?Device::height:Device::stereo);
    }
    return std::exp2(value.value_or(0.)/6);
}
TargetPlan TargetReader::read(detail::Bits& b,unsigned streams) {
    require(streams && streams<=512,Error::limit);
    if (b.flag()) {
        unsigned n=b.flag()?b.get(5):32;
        require(n);
        std::vector<uint8_t> bytes(n);
        for (auto& v:bytes) v=uint8_t(b.get(8));
        if (!bytes.back()) {
            bytes.pop_back();
            label=std::move(bytes);
            pending.clear();
            chunks=0;
        } else {
            require(++chunks<=255,Error::limit);
            bool end=n>=2 && !bytes[n-2];
            pending.insert(pending.end(),bytes.begin(),bytes.end()-2*end);
            if (end) {
                if (chunks==bytes.back()) label=pending;
                pending.clear();
                chunks=0;
            }
        }
    }
    TargetPlan result{label,{}};
    const unsigned count=b.extended(2)+1;
    require(count && count<=64,Error::limit);
    for (unsigned i=0;i<count;++i) {
        auto& target=result.targets.emplace_back();
        target.level=b.get(3);
        target.devices=b.get(4);
        if (b.flag()) b.skip(4);
        if (b.flag()) {
            unsigned code=b.get(6);
            target.duckDb=code==63?-std::numeric_limits<double>::infinity():-double(code);
        }
        if (b.flag()) {
            unsigned code=b.get(5);
            target.correction=code==31?0:(15.-code)*.5;
        }
        for (unsigned j=0;j<streams;++j) {
            auto& choice=target.streams.emplace_back();
            choice.active=b.flag();
            if (choice.active) choice.index=detail::limited(b.extended(1),64);
        }
    }
    return result;
}
}
