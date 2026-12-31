#include "ajoc.hpp"
#include <algorithm>
#include <cmath>
namespace ac4 {
using namespace detail;
AjocTables::AjocTables(Bytes bytes) {
    require(bytes.size()==packSize);
    Bits b(bytes);
    for (auto& kind:books) for (auto& resolution:kind) for (auto& tree:resolution) tree.init(b);
    for (unsigned k=0;k<64;++k) for (unsigned i=0;i<8;++i) {
        const unsigned group=groups[k][i]=b.get(8);
        require(group<23 && (!k ? !group : group>=groups[k-1][i] && group<=groups[k-1][i]+1));
    }
    require(!b.remaining());
}
namespace {
struct Row {
    bool present{},coarse{};
    unsigned mask{},code{};
};
double coefficient(Bits& b) {
    if (!b.flag()) return 0;
    const unsigned hi=b.get(3);
    if (hi==7) return 1;
    return (1+hi*2+b.get(1))/15.;
}
}
AjocPacket AjocReader::read(Bits& b,const AjocTables& tables,unsigned m,unsigned n,unsigned slots,bool independent) {
    require(m && m<=16 && n && n<=128 && slots && slots<=32,Error::limit);
    if (independent) {
        inputs=m;outputs=n;
        previous.assign(n*23,{});
        dialogue.clear();
        maximum=0;
    }
    require(m==inputs && n==outputs);
    AjocPacket packet;
    packet.inputs=m;packet.outputs=n;
    const unsigned d=packet.decorrelators=b.get(3);
    const unsigned width=m+d;
    for (unsigned j=0;j<d;++j) if (b.flag()) packet.enabled|=1u<<j;
    std::vector<Row> rows(n);
    for (auto& row:rows) row.present=b.flag();
    const auto count=b.get(2);
    require(count<=2);
    packet.points.resize(count);
    for (auto& point:packet.points) {
        point.start=b.get(5);
        point.duration=b.get(6)+1;
        require(point.start<slots);
        point.matrix.resize(n*width);
    }
    if (count) for (auto& row:rows) if (row.present) {
        row.code=b.get(3);
        row.coarse=b.flag();
        if (b.flag()) {
            for (unsigned j=0;j<width;++j) if (j<m || (packet.enabled&(1u<<(j-m))))
                if (b.flag()) row.mask|=1u<<j;
        } else row.mask=(1u<<width)-1;
    }
    const bool noTime=b.flag();
    for (unsigned o=0;o<n;++o) {
        const auto& row=rows[o];
        if (!row.present) continue;
        const unsigned bands=tables.groups[63][row.code]+1;
        for (unsigned p=0;p<count;++p) for (unsigned j=0;j<width;++j) {
            const bool wet=j>=m;
            auto& prior=previous[o*23+(wet?16+j-m:j)];
            const int center=(wet?20:50)>>(row.coarse?1:0);
            if (!(row.mask&(1u<<j))) {
                prior.fill(center);
                continue;
            }
            const auto& book=tables.books[wet][row.coarse];
            const bool time=(p || !noTime) && b.flag();
            for (unsigned k=0;k<bands;++k) {
                if (time) prior[k]+=book[2].read(b,true);
                else if (k) prior[k]=(prior[k-1]+book[1].read(b,false))%(2*center+1);
                else prior[0]=book[0].read(b,false);
                require(prior[k]>=0 && prior[k]<=2*center);
            }
            auto& values=packet.points[p].matrix[o*width+j];
            for (unsigned k=0;k<64;++k) {
                int q=prior[tables.groups[k][row.code]];
                values[k]=(q-center)*(row.coarse?205./1024:205./2048);
            }
        }
    }
    const bool config=b.flag(),keep=b.flag();
    if (config) {
        maximum=3*(b.get(2)+1);
        dialogue.clear();
        for (unsigned o=0;o<n;++o) if (b.flag()) dialogue.push_back({o,{}});
    }
    if (!keep || independent || config) for (auto& line:dialogue)
        for (unsigned j=0;j<m;++j) line.downmix[j]=coefficient(b);
    packet.maximum=maximum;
    packet.dialogue=dialogue;
    packet.endBit=b.position();
    return packet;
}
void AjocSynthesis::ramp(const AjocPacket& packet,const AjocPoint& point,double boost) {
    const unsigned m=packet.inputs,n=packet.outputs,d=packet.decorrelators,w=m+d;
    require(point.duration && point.duration<=64 && point.matrix.size()==n*w);
    remaining=point.duration;
    std::fill(step.begin(),step.end(),AjocBand{});
    std::copy(point.matrix.begin(),point.matrix.end(),step.begin());
    for (unsigned o=0;o<n;++o) for (unsigned j=0;j<d;++j) {
        auto& wet=step[o*w+m+j];
        for (unsigned i=0;i<m;++i) {
            auto& dry=step[o*w+i];
            auto& pre=step[n*w+j*m+i];
            for (unsigned k=0;k<64;++k) pre[k]+=std::abs(wet[k])*dry[k];
        }
    }
    for (const auto& line:packet.dialogue) {
        require(line.object<n);
        for (unsigned j=0;j<w;++j) for (auto& x:step[line.object*w+j]) x*=boost;
    }
    for (size_t i=0;i<step.size();++i) for (unsigned k=0;k<64;++k)
        step[i][k]=(step[i][k]-current[i][k])/remaining;
}
std::vector<QmfFrame> AjocSynthesis::core(const AjocPacket& p,std::span<const QmfFrame> x,
                                          unsigned slots,double db) {
    const unsigned m=p.inputs,n=p.outputs,d=p.decorrelators;
    require(m && m<=16 && n && n<=128 && d<=7 && slots && slots<=32 && x.size()==m &&
            p.points.size()<=2 && p.dialogue.size()<=n && db>=0 && db<=12);
    if (previousMix.empty()) {
        require(current.empty());
        inputs=m;
        outputs=n;
        previousMix.resize(n);
        current.resize(n*m);
        step.resize(n*m);
    }
    require(inputs==m && outputs==n,Error::unsupported);
    const auto boost=std::pow(10.,std::min(db,double(p.maximum))/20)-1;
    std::vector<std::array<double,16>> next(n);
    for (const auto& row:p.dialogue) {
        require(row.object<n);
        next[row.object]=row.downmix;
    }
    std::vector<QmfFrame> out(x.begin(),x.end());
    for (unsigned t=0;t<slots;++t) {
        // II 5.7.3.4, pseudocode 17. Evaluate the existing ramp
        // at this knot before setting the slope for the next slot.
        if (remaining) {
            for (unsigned i=0;i<n*m;++i) for (unsigned k=0;k<64;++k) current[i][k]+=step[i][k];
            --remaining;
        }
        for (const auto& pt:p.points) if (pt.start==t) {
            require(pt.duration && pt.duration<=64 && pt.matrix.size()==n*(m+d));
            remaining=pt.duration;
            for (unsigned j=0;j<n;++j) for (unsigned i=0;i<m;++i) {
                const auto& dst=pt.matrix[j*(m+d)+i];
                const auto& src=current[j*m+i];
                auto& delta=step[j*m+i];
                for (unsigned k=0;k<64;++k) delta[k]=(dst[k]-src[k])/remaining;
            }
        }
        // II 5.8.2.4. Interpolate the two matrices on their own clocks.
        if (boost>0) for (const auto& row:p.dialogue) {
            const auto j=row.object;
            QmfSlot estimate{};
            for (unsigned i=0;i<m;++i) for (unsigned k=0;k<64;++k)
                estimate[k]+=current[j*m+i][k]*x[i][t][k];
            for (unsigned i=0;i<m;++i) {
                const auto h=std::lerp(previousMix[j][i],next[j][i],double(t+1)/slots);
                for (unsigned k=0;k<64;++k) out[i][t][k]+=h*boost*estimate[k];
            }
        }
    }
    previousMix=std::move(next);
    return out;
}
std::vector<QmfFrame> AjocSynthesis::apply(const AjocPacket& packet,const AcplTables& tables,
                                           std::span<const QmfFrame> x,unsigned slots,double db) {
    const unsigned m=packet.inputs,n=packet.outputs,d=packet.decorrelators,w=m+d;
    require(previousMix.empty() && m && m<=16 && n && n<=128 && d<=7 && x.size()==m && slots && slots<=32);
    require(db>=0 && db<=12 && packet.points.size()<=2 && packet.dialogue.size()<=n);
    const double boost=std::pow(10.,std::min(db,double(packet.maximum))/20);
    if (current.empty()) {
        inputs=m;
        outputs=n;
        current.resize(n*w+d*m);
        step.resize(current.size());
        filters.resize(d);
    }
    require(inputs==m && outputs==n,Error::unsupported);
    if (filters.size()!=d) {
        // Keep each surviving coefficient and its in-flight ramp at its
        // logical index. New wet columns and input rows start at silence.
        const auto old=unsigned(filters.size());
        const auto shared=std::min(d,old);
        auto reshape=[&](std::vector<AjocBand>& values) {
            std::vector<AjocBand> next(n*w+d*m);
            for (unsigned o=0;o<n;++o)
                std::copy_n(values.begin()+o*(m+old),m+shared,next.begin()+o*w);
            std::copy_n(values.begin()+n*(m+old),shared*m,next.begin()+n*w);
            values.swap(next);
        };
        reshape(current);
        reshape(step);
        filters.resize(d);
    }
    std::vector<QmfFrame> out(n);
    for (unsigned t=0;t<slots;++t) {
        // II 5.7.3.4, pseudocode 17. Evaluate the existing ramp
        // at this knot before setting the slope for the next slot.
        if (remaining) {
            for (size_t i=0;i<step.size();++i) for (unsigned k=0;k<64;++k) current[i][k]+=step[i][k];
            --remaining;
        }
        for (const auto& p:packet.points) if (p.start==t) ramp(packet,p,boost);
        std::array<QmfSlot,7> wet{};
        for (unsigned j=0;j<d;++j) if (packet.enabled&(1u<<j)) {
            QmfSlot u{};
            for (unsigned i=0;i<m;++i) {
                auto& coeff=current[n*w+j*m+i];
                for (unsigned k=0;k<64;++k) u[k]+=coeff[k]*x[i][t][k];
            }
            wet[j]=filters[j].process(tables,u,(j*2)%3);
        }
        for (unsigned o=0;o<n;++o) for (unsigned i=0;i<w;++i) {
            const auto& source=i<m?x[i][t]:wet[i-m];
            auto& coeff=current[o*w+i];
            for (unsigned k=0;k<64;++k) out[o][t][k]+=coeff[k]*source[k];
        }
    }
    return out;
}
}
