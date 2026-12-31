#include "pcm.hpp"
#include "compand.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace ac4 {
bool compand(std::span<QmfFrame> q,const CompandControl& ctl,unsigned lower,
             std::span<const unsigned> upper,unsigned begin,unsigned end) noexcept {
    if (q.size()>5) return false;
    std::array<std::span<QmfSlot>,5> rows;
    for (unsigned c=0;c<q.size();++c) rows[c]=q[c];
    return compandSlots(std::span(rows).first(q.size()),ctl,lower,upper,begin,end);
}

static bool process(std::span<std::span<QmfSlot>> q,const CompandControl& ctl,unsigned lower,
                  std::span<const unsigned> upper,unsigned begin,unsigned end,
                  std::span<const unsigned> first,std::span<const unsigned> last) noexcept {
    if (q.empty() || q.size()>5 || q.size()!=ctl.count || q.size()!=upper.size() ||
        end>38 || begin>=end) return false;
    constexpr double alpha=.65;
    const auto curve=[](double x) {return std::pow(x,(1-alpha)/alpha);};
    const double scale=std::exp2(1/alpha);
    std::array<double,38> shared{};
    std::array<std::array<double,38>,5> gain{};
    for (unsigned c=0;c<q.size();++c) {
        if (end>q[c].size() || upper[c]>64 || lower>=upper[c]) return false;
        double sum=0;
        for (unsigned j=begin;j<end;++j) {
            double level=0;
            for (unsigned k=lower;k<upper[c];++k) {
                const auto x=q[c][j][k];
                const auto a=std::abs(x.real()), b=std::abs(x.imag());
                if (!(a<=1e100 && b<=1e100)) return false;
                level+=std::max(a,b)+.5*std::min(a,b);
            }
            // I 5.7.5.2. The detector measures full-scale fractions.
            level*=pcmUnit*.9105/(upper[c]-lower);
            sum+=level;
            gain[c][j]=curve(level);
            shared[j]+=gain[c][j]/q.size();
        }
        if (!ctl.sync && !ctl.enabled[c])
            gain[c].fill(ctl.average ? curve(sum/(end-begin)) : 1/scale);
    }
    if (ctl.sync && !ctl.enabled[0]) {
        const double sum=std::accumulate(shared.begin(),shared.end(),0.);
        shared.fill(ctl.average ? sum/(end-begin) : 1/scale);
    }
    for (unsigned c=0;c<q.size();++c) {
        if (!ctl.average && !ctl.enabled[ctl.sync?0:c]) continue;
        const unsigned a=first.empty()?begin:first[c],z=last.empty()?end:last[c];
        for (unsigned j=a;j<z;++j) {
            const auto g=scale*(ctl.sync?shared[j]:gain[c][j]);
            for (unsigned k=lower;k<upper[c];++k) q[c][j][k]*=g;
        }
    }
    return true;
}

bool compandSlots(std::span<std::span<QmfSlot>> q,const CompandControl& ctl,unsigned lower,
                  std::span<const unsigned> upper,unsigned begin,unsigned end) noexcept {
    return process(q,ctl,lower,upper,begin,end,{},{});
}

bool synchronizedCompand(std::span<std::span<QmfSlot>> q,const CompandControl& ctl,unsigned lower,
                         std::span<const unsigned> upper,std::span<const unsigned> first,
                         std::span<const unsigned> last) noexcept {
    if (!ctl.sync || q.empty() || q.size()>5 || q.size()!=first.size() || q.size()!=last.size()) return false;
    unsigned begin=38,end=0;
    for (unsigned c=0;c<q.size();++c) {
        if (first[c]>=last[c]) return false;
        begin=std::min(begin,first[c]);
        end=std::max(end,last[c]);
    }
    // I 5.7.5.2 uses all M inputs for each shared gain. Measure once
    // across the union, then write only the slots each envelope owns.
    for (unsigned c=0;c<q.size();++c)
        if (first[c]>=last[0] || last[c]<=first[0]) return false;
    return process(q,ctl,lower,upper,begin,end,first,last);
}
}
