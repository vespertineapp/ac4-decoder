#include "asf.hpp"
#include "bits.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <memory>

namespace ac4 {
using namespace detail;
namespace {
unsigned escape(Bits& bits) {
    unsigned width=4;
    while (bits.flag()) require(++width<=12);
    return (1u<<width)+bits.get(width);
}

template<class ReadSymbol>
void tuple(Bits& bits, unsigned book, double* dst, ReadSymbol symbol) {
    constexpr unsigned radix[]={0,3,3,3,3,9,9,8,8,13,13,17};
    constexpr int bias[]={0,1,1,0,0,4,4,0,0,0,0,0};
    unsigned index=symbol(book);
    const unsigned dim=book<=4 ? 4 : 2;
    for (unsigned i=dim; i>0; --i) {
        dst[i-1]=int(index%radix[book])-bias[book];
        index/=radix[book];
    }
    if (bias[book]) return;
    for (unsigned i=0;i<dim;++i)
        if (dst[i]!=0 && bits.flag()) dst[i]=-dst[i];
    if (book==11) for (unsigned i=0;i<2;++i)
        if (std::abs(dst[i])==16) dst[i]=std::copysign(double(escape(bits)),dst[i]);
}

struct Band {
    unsigned start, end;
    bool high{};
    bool joint{};
    int alpha{};
};
struct Windows {
    unsigned index, count, bands, begin, nominal;
    std::span<const unsigned> edges;
};
struct Layout {
    std::vector<Windows> groups;
    std::vector<Band> bands;
};

struct Extension {
    Bits data;
    unsigned scale;
    std::optional<bool> split;
    unsigned extra[2]{};
    void read(bool different) {
        if (scale==1) return;
        if (split) {
            require(*split==different,Error::unsupported);
            return;
        }
        split=different;
        extra[0]=data.get(6);
        extra[1]=different ? data.get(6) : extra[0];
    }
};

unsigned sideWidth(unsigned n) { return n>=480 ? 5 : n>=240 ? 4 : 3; }

template<class Counts>
Layout remap(Layout result,Counts count) {
    result.bands.clear();
    unsigned pos=0;
    for (auto& g:result.groups) {
        g.nominal=g.bands=count(g);
        require(g.bands<g.edges.size());
        g.begin=unsigned(result.bands.size());
        for (unsigned j=0;j<g.bands;++j) {
            const auto end=pos+g.count*(g.edges[j+1]-g.edges[j]);
            require(end<=8192);
            result.bands.push_back({pos,end});
            pos=end;
        }
    }
    return result;
}

Layout framing(Bits& b, std::vector<unsigned>& windows, unsigned base, const BandEdges& tables,
               Extension& hsf, bool lfe=false,Layout* dual=nullptr,bool limitedSide=false) {
    Layout layout;
    const bool split=base>=1536;
    const unsigned depth=split ? 4 : base>=768 ? 3 : 2;
    const auto top=base<<(4-depth);
    require(top==2048 || top==1920 || top==1536);
    const auto& offsets=tables[top==2048 ? 0 : top==1920 ? 1 : 2];
    const bool full=lfe || (split && b.flag());
    const unsigned a=full ? depth : b.get(2);
    const unsigned z=split && !full ? b.get(2) : a;
    require(a<=depth && z<=depth);
    require(lfe || hsf.scale!=4 || base>512 || a<2);
    if (!lfe) hsf.read(a!=z);
    auto edges=[&](unsigned index) {
        const auto& all=offsets[index];
        const auto end=std::find(all.begin(),all.end(),(top>>(4-index))*hsf.scale);
        require(end!=all.end());
        return std::span(all.begin(),end+1);
    };
    unsigned sideCount[5]{};
    auto count=[&](unsigned i) {
        const unsigned width=lfe ? (split ? 3 : 2) :
                             limitedSide ? sideWidth(edges(i).back()) : std::min(4u+i,6u);
        const unsigned n=b.get(width);
        if (dual) sideCount[i]=b.get(width);
        require(n<edges(i).size());
        return n;
    };
    const unsigned low=count(a);
    const unsigned high=a==z ? low : count(z);
    const unsigned first=full ? 1 : split ? 8u>>a : (1u<<depth)>>a;
    const unsigned total=full || !split ? first : first+(8u>>z);
    for (unsigned w=0;w<total;++w) {
        const auto index=w<first?a:z;
        const auto e=edges(index);
        windows.push_back(e.back());
        if (w==0 || (w==first && a!=z) || !b.flag()) {
            const unsigned nominal=w<first?low:high;
            const unsigned bands=nominal+(lfe ? 0 : hsf.extra[w<first?0:1]);
            require(bands<e.size());
            layout.groups.push_back({index,1,bands,0,nominal,e});
        } else ++layout.groups.back().count;
    }
    unsigned pos=0;
    for (auto& g:layout.groups) {
        g.begin=unsigned(layout.bands.size());
        const auto edges=g.edges;
        for (unsigned s=0;s<g.bands;++s) {
            const auto end=pos+(edges[s+1]-edges[s])*g.count;
            require(end<=base*hsf.scale);
            layout.bands.push_back({pos,end,edges[s]>=edges.back()/hsf.scale});
            pos=end;
        }
    }
    if (dual) *dual=remap(layout,[&](const Windows& g){return sideCount[g.index];});
    return layout;
}

template<class ReadSymbol>
void stereoInfo(Bits& b, Layout& layout, ReadSymbol symbol) {
    const unsigned mode=b.get(2);
    auto& bands=layout.bands;
    for (auto& band:bands) { band.joint=false; band.alpha=0; }
    if (mode!=3) {
        for (const auto& g:layout.groups) for (unsigned i=0;i<g.bands;++i)
            bands[g.begin+i].joint=mode==2 || (mode==1 && i<g.nominal && b.flag());
        return;
    }
    const bool all=b.flag();
    for (const auto& g:layout.groups) for (unsigned s=0;s<g.nominal;s+=2) {
        bool active=all || b.flag();
        bands[g.begin+s].joint=active;
        if (s+1<g.nominal) bands[g.begin+s+1].joint=active;
    }
    const bool temporal=layout.groups.size()>1 && b.flag();
    const Windows* prev=nullptr;
    for (const auto& g:layout.groups) {
        for (unsigned s=0;s<g.nominal;s+=2) {
            auto& current=bands[g.begin+s];
            if (!current.joint) continue;
            int alpha=int(symbol(0))-60;
            if (temporal && prev && prev->nominal==g.nominal) alpha+=bands[prev->begin+s].alpha;
            else if (s) alpha+=bands[g.begin+s-2].alpha;
            current.alpha=alpha;
            if (s+1<g.nominal) bands[g.begin+s+1].alpha=alpha;
        }
        prev=&g;
    }
}

void ungroup(const Layout& layout, Spectrum& lines) {
    // Hosts may decode on a thread with a small stack. Keep whole spectra on the heap.
    const auto scratch=std::make_unique<Spectrum>();
    auto& ordered=*scratch;
    unsigned dst=0, src=0;
    for (const auto& g:layout.groups) {
        const auto edges=g.edges;
        for (unsigned s=0;s<g.bands;++s)
            for (unsigned w=0;w<g.count;++w)
                for (unsigned k=edges[s];k<edges[s+1];++k)
                    ordered[dst+w*edges.back()+k]=lines[src++];
        dst+=g.count*edges.back();
    }
    lines=ordered;
}

std::vector<unsigned> sections(Bits& bits, const Layout& layout) {
    std::vector<unsigned> books;
    books.reserve(layout.bands.size());
    for (const auto& g:layout.groups) {
        const unsigned width=g.index<=2 ? 3 : 5;
        unsigned remaining=g.bands;
        while (remaining) {
            // Table 39 stops at max_sfb. Its final section can cross the split.
            require(g.bands-remaining<g.nominal);
            unsigned cb=bits.get(4);
            require(cb<=11);
            unsigned count=1, extra;
            do {
                extra=bits.get(width);
                count+=extra;
                require(count<=remaining);
            } while (extra==(1u<<width)-1);
            books.insert(books.end(),count,cb);
            remaining-=count;
        }
    }
    return books;
}

template<class ReadSymbol>
void reconstruct(Bits& bits, Bits& high, const Layout& layout, Spectrum& lines, ReadSymbol read,
                 const std::array<float,256>& table, unsigned sequence) {
    const auto codes=sections(bits,layout);
    const auto& bands=layout.bands;
    int exponent=0;
    bool first=true, fill=false;
    std::vector<double> power(bands.size());
    std::vector<unsigned> delta(bands.size());
    auto layer=[&](Bits& in, bool upper) {
        auto symbol=[&](unsigned book){return read(in,book);};
        for (unsigned s=0;s<bands.size();++s) if (bands[s].high==upper && codes[s]) {
            const unsigned width=codes[s]<=4 ? 4 : 2;
            for (unsigned k=bands[s].start;k<bands[s].end;k+=width)
                tuple(in,codes[s],&lines[k],symbol);
        }
        if (!upper) exponent=int(in.get(8));
        for (unsigned s=0;s<bands.size();++s) {
            const auto& band=bands[s];
            if (band.high!=upper || !codes[s]) continue;
            bool any=false;
            for (unsigned k=band.start;k<band.end;++k) any|=lines[k]!=0;
            if (!any) continue;
            if (!first) exponent+=int(symbol(0))-60;
            require(exponent>=0 && exponent<=255);
            first=false;
            const double gain=std::exp2((exponent-100)*0.25);
            for (unsigned k=band.start;k<band.end;++k) {
                const double value=lines[k];
                lines[k]=gain*value*std::cbrt(std::abs(value));
                power[s]+=lines[k]*lines[k];
            }
            power[s]/=band.end-band.start;
        }
        if (!upper) fill=in.flag();
        if (fill) for (unsigned s=0;s<bands.size();++s)
            if (bands[s].high==upper && power[s]==0) delta[s]=symbol(12);
    };
    layer(bits,false);
    layer(high,true);
    if (!fill) return;
    Draws generator(sequence);
    double level=-1000;
    for (double mean:power) if (mean>0) { level=1.44269504*std::log(mean); break; }
    for (unsigned s=0;s<bands.size();++s) {
        if (power[s]>0) { level=1.44269504*std::log(power[s]); continue; }
        if (!delta[s]) continue;
        level+=int(delta[s])-17;
        const auto amplitude=std::exp2(0.5*level);
        require(std::isfinite(amplitude));
        for (unsigned k=bands[s].start;k<bands[s].end;++k) {
            lines[k]=amplitude*generator.next(table);
            require(std::abs(lines[k])<=std::numeric_limits<float>::max());
        }
    }
}
}

MusicAsf::MusicAsf(Bytes data) {
    // Node count is bounded by the number of entries times the maximum depth.
    constexpr unsigned count[]={121,81,81,81,81,81,81,64,64,169,169,289,22};
    require(data.size()==packSize);
    Bits b(data);
    for (unsigned book=0;book<trees.size();++book) {
        auto& tree=trees[book];
        tree.emplace_back();
        for (unsigned i=0;i<count[book];++i) {
            auto n=b.get(8);
            const auto word=b.get(32);
            require(n && n<=17 && (word>>n)==0);
            int node=0;
            while (n) {
                require(tree[node].symbol<0);
                const auto bit=(word >> --n)&1;
                if (tree[node].child[bit]<0) {
                    tree[node].child[bit]=int(tree.size());
                    tree.emplace_back();
                }
                node=tree[node].child[bit];
            }
            const auto& leaf=tree[node];
            require(leaf.symbol<0 && leaf.child[0]<0 && leaf.child[1]<0);
            tree[node].symbol=int(i);
        }
    }
    for (auto& value : noise) {
        value=std::bit_cast<float>(b.get(32));
        require(std::abs(value)<=16);
    }
    unsigned family=0;
    for (unsigned top : {2048,1920,1536}) {
        for (unsigned i=0;i<5;++i) {
            const auto n=top>>(4-i);
            require(b.get(16)==n);
            const auto count=b.get(8);
            require(count>=2 && count<=112);
            auto& edges=offsets[family][i];
            for (unsigned j=0;j<count;++j) {
                const auto v=b.get(16);
                require(j ? v>edges.back() && v-edges.back()<=128 && v%4==0 : v==0);
                edges.push_back(v);
            }
            require(edges.back()==4*n);
            for (auto stop : {n,2*n})
                require(std::binary_search(edges.begin(),edges.end(),stop));
        }
        ++family;
    }
    speech.read(b);
    family=0;
    for (unsigned top:{2048,1920,1536}) {
        for (unsigned i=4;i>0;--i) {
            const auto bits=sideWidth(top>>(4-i));
            for (unsigned master=0;master<(1u<<bits);++master) {
                unsigned limit=master;
                for (unsigned j=i;j--;) {
                    const auto n=b.get(8);
                    require(n<=limit && n<offsets[family][j].size());
                    side[family][i][master][j]=n;
                    limit=n;
                }
            }
        }
        ++family;
    }
    require(!b.remaining());
}

Spectra MusicAsf::decode(Bytes audio, unsigned channels, unsigned sequence, unsigned base,
                         unsigned scale, Bytes extension, bool independent) {
    require(channels==1 || channels==2,Error::unsupported);
    return element(audio,channels-1,sequence,base,scale,extension,independent);
}

namespace {
bool compatible(const Layout& a,const Layout& b) {
    if (a.groups.size()!=b.groups.size()) return false;
    for (size_t i=0;i<a.groups.size();++i) {
        const auto& x=a.groups[i];
        const auto& y=b.groups[i];
        if (x.index!=y.index || x.bands!=y.bands || x.count!=y.count) return false;
    }
    return true;
}

void mix(Spectrum& x,Spectrum& y,const Layout& layout,bool predictionOnly=false) {
    for (const auto& band:layout.bands) if (band.joint) {
        for (unsigned i=band.start;i<band.end;++i) {
            const double residual=y[i]+band.alpha*0.1*x[i];
            if (predictionOnly) y[i]=residual;
            else {
                y[i]=x[i]-residual;
                x[i]+=residual;
            }
        }
    }
}
}

Spectra MusicAsf::element(Bytes audio,unsigned mode,unsigned sequence,unsigned base,
                          unsigned scale,Bytes extension,bool independent) {
    require(mode<=15);
    Bits prefix(audio);
    require(prefix.get(mode==0 || mode==2 || mode==15 ? 1 :
                       mode==3 || mode==4 || mode>=11 ? 3 : 2)==0,Error::unsupported);
    auto out=core(audio,mode,sequence,base,scale,extension,independent);
    require(!out.config.codec,Error::unsupported);
    return out;
}

Spectra MusicAsf::core(Bytes audio,unsigned mode,unsigned sequence,unsigned base,
                       unsigned scale,Bytes extension,bool independent,
                       SpectralExtensionReader* reader,bool additionalBase,ObjectBass bass,unsigned variable,
                       bool separateDialogue) {
    require(!separateDialogue || (mode==2 && bass==ObjectBass::none && scale==1));
    require(scale==1 || scale==2 || scale==4);
    require(scale!=1 || extension.empty());
    require(base==384 || base==512 || base==768 || base==960 || base==1024 ||
            base==1536 || base==1920 || base==2048);
    require(mode<=15 && sequence<=1020);
    const bool immersive=mode>=11 && mode<=14;
    require(!variable || (variable<=16 && mode==0 && scale==1 && bass!=ObjectBass::alone));
    const bool leading=!variable && bass!=ObjectBass::none;
    require(!leading || (mode<=3 && scale==1));
    const bool hasLow=bass!=ObjectBass::none || (mode>=4 && mode%2==0);
    const unsigned main=variable?variable:bass==ObjectBass::alone?0:mode<=1 ? mode+1 : mode==2 ? 3 : mode<=4 ? 5 :
                        mode<=10 ? 7 : mode<=12 ? 11 : mode<=14 ? 13 : 24;
    const unsigned count=main+hasLow;
    Bits b(audio);
    if (variable && b.flag()) b.skip(variable);
    Extension hsf{Bits(extension),scale,{}};
    Spectra result;
    result.channels=count;
    result.lines.resize(count);
    result.windows.resize(count);
    states.resize(count);
    std::vector<Layout> layout(count);
    std::vector<bool> ssf(count);
    auto symbol=[&](Bits& in,unsigned book) {
        const auto& tree=trees[book];
        require(!tree.empty());
        int cur=0;
        while (tree[cur].symbol<0) {
            cur=tree[cur].child[in.get(1)];
            require(cur>=0);
        }
        return unsigned(tree[cur].symbol);
    };
    auto info=[&](unsigned c,bool allowSpeech=false,bool lfe=false,bool limited=false) {
        if (allowSpeech && b.flag()) {
            require(scale==1,Error::unsupported);
            ssf[c]=true;
        } else layout[c]=framing(b,result.windows[c],base,offsets,hsf,lfe,nullptr,limited);
    };
    auto data=[&](unsigned c) {
        if (ssf[c]) {
            speech.decode(b,independent,base,states[c],noise,result.lines[c],result.windows[c]);
        } else {
            states[c].bands=0;
            reconstruct(b,hsf.data,layout[c],result.lines[c],symbol,noise,sequence);
        }
    };
    auto mono=[&](unsigned c,bool lfe=false) {
        info(c,!lfe,lfe);
        data(c);
    };
    auto parameter=[&](unsigned c) {
        auto l=layout[c];
        require(!l.groups.empty());
        stereoInfo(b,l,[&](unsigned book){return symbol(b,book);});
        return l;
    };
    auto joint=[&](std::initializer_list<unsigned> indices,bool allowSpeech=false) {
        const auto n=indices.size();
        const auto* id=indices.begin();
        if (n==2 && !b.flag()) {
            for (auto c:indices) info(c,allowSpeech);
            for (auto c:indices) data(c);
            return;
        }
        info(id[0]);
        for (size_t i=1;i<n;++i) {
            layout[id[i]]=layout[id[0]];
            result.windows[id[i]]=result.windows[id[0]];
        }
        const auto selector=n==3 || n==5 ? b.get(4) : 0;
        require(selector<12);
        std::array<Layout,5> params;
        for (size_t i=0;i<(n<=3?n-1:n);++i) params[i]=parameter(id[0]);
        for (auto c:indices) data(c);
        // Table 159 refers to sf_data tracks before table 178. Decode the
        // omitted track as well so that selector changes retain overlap.
        if (separateDialogue) return;
        unsigned k=0;
        auto apply=[&](size_t u,size_t v,bool reverse=false) {
            if (reverse) std::swap(u,v);
            mix(result.lines[id[u]],result.lines[id[v]],params[k++]);
        };
        if (n==3 || n==5) {
            // Factor table 178 into two oriented pair operations. Selectors
            // in the second half reverse both orientations.
            bool reverse=selector>=6;
            switch (selector%6) {
                case 0: apply(0,1,reverse); apply(0,2,reverse); break;
                case 1: apply(1,0,reverse); apply(1,2,reverse); break;
                case 2: apply(0,2,reverse); apply(0,1,reverse); break;
                case 3: apply(1,2,reverse); apply(0,2,reverse); break;
                case 4: apply(0,2,reverse); apply(1,2,reverse); break;
                case 5: apply(2,1,reverse); apply(0,1,reverse); break;
            }
        } else apply(0,1);
        if (n>=4) {
            apply(n-2,n-1);
            apply(0,n-2);
            apply(1,n-1);
        }
    };
    auto combine=[&](unsigned first,unsigned second,const Layout& params,bool predict=false) {
        if (std::none_of(params.bands.begin(),params.bands.end(),[](auto v){return v.joint;})) return;
        require(compatible(layout[first],layout[second]),Error::unsupported);
        mix(result.lines[first],result.lines[second],params,predict);
    };
    // Restore the side channel to the primary grouping before a paired
    // operation. Independently coded high bands remain zero on the side.
    auto fitSide=[&](unsigned left,unsigned right,const Layout& p) {
        auto& src=layout[right];
        auto& dst=layout[left];
        require(src.groups.size()==dst.groups.size());
        const auto scratch=std::make_unique<Spectrum>();
        auto& expanded=*scratch;
        for (size_t j=0;j<src.groups.size();++j) {
            const auto& a=src.groups[j];
            const auto& z=dst.groups[j];
            require(a.bands<=z.bands,Error::unsupported);
            for (unsigned k=0;k<a.bands;++k) {
                const auto& band=src.bands[a.begin+k];
                std::copy_n(result.lines[right].begin()+band.start,band.end-band.start,
                            expanded.begin()+dst.bands[z.begin+k].start);
            }
        }
        result.lines[right]=expanded;
        src=dst;
        combine(left,right,p);
    };
    auto residual=[&](unsigned source,unsigned dest) {
        unsigned largest=0;
        for (unsigned j=source;j<source+2;++j) {
            require(!layout[j].groups.empty());
            for (const auto& g:layout[j].groups) largest=std::max(largest,g.index);
        }
        const auto family=base==2048 || base==1024 || base==512 ? 0 :
                          base==1920 || base==960 ? 1 : 2;
        const auto master=b.get(sideWidth((family==0?2048:family==1?1920:1536)>>(4-largest)));
        Layout params[2];
        for (unsigned j=0;j<2;++j) {
            const unsigned c=source+j;
            result.windows[dest+j]=result.windows[c];
            layout[dest+j]=remap(layout[c],[&](const Windows& g) {
                return largest==g.index ? master : unsigned(side[family][largest][master][g.index]);
            });
            params[j]=parameter(c);
        }
        for (unsigned j=0;j<2;++j) {
            data(dest+j);
            fitSide(source+j,dest+j,params[j]);
        }
    };
    if (leading) {
        mono(main,true);
        if (!main) {
            ungroup(layout[0],result.lines[0]);
            result.consumed=b.position();
            return result;
        }
    }
    const unsigned width=mode==0 || mode==2 || mode==15 ? 1 :
                         mode==3 || mode==4 || immersive ? 3 : 2;
    const unsigned codec=immersive ? (b.flag()?4:b.get(2)) : b.get(width);
    require(codec<=4);
    require(!codec || scale==1,Error::unsupported);
    auto& cfg=result.config;
    cfg.codec=codec;
    cfg.mode=mode;
    cfg.variable=variable;
    if (codec && !independent) {
        require(previous && previous->mode==mode && previous->codec==codec && previous->variable==variable,Error::unsupported);
        cfg=*previous;
    } else if (codec) {
        cfg.quantize=b.flag();
        cfg.start=b.get(3);
        cfg.stop=b.get(2);
        cfg.scale=b.flag();
        cfg.interpolate=b.flag();
        cfg.preflat=b.flag();
        cfg.limit=b.flag();
        cfg.noiseGroups=b.get(2);
        cfg.moreEnvelopes=b.flag();
        cfg.resolution=b.get(2);
        if (codec==2 || codec==3 || (codec==4 && !immersive)) {
            cfg.paramBands=b.get(2);
            cfg.quant0=b.flag();
            if (codec==2) cfg.couplingStart=1+b.get(3);
            if (codec==4) cfg.quant1=b.flag();
        }
    }
    if (hasLow && !leading && !variable) mono(main,true);
    auto& comp=result.compand;
    if (codec && mode!=15) {
        if (variable) comp.count=variable<=5?variable:0;
        else if (mode<=2) comp.count=codec==1 ? mode+1 : 1;
        else if (mode<=4) comp.count=codec==1 ? 5 : codec==4 ? 2 : 3;
        else if (immersive ? codec==4 : codec>1) comp.count=5;
    }
    if (comp.count) {
        comp.sync=comp.count>1 && b.flag();
        bool need=false;
        for (unsigned c=0;c<comp.count;++c) {
            comp.enabled[c]=comp.sync && c ? comp.enabled[0] : b.flag();
            need|=!comp.enabled[c];
        }
        comp.average=need && b.flag();
    }
    if (variable) {
        if (hasLow) mono(main,true);
        if (main==1) mono(0);
        else {
            unsigned c=0;
            for (;c+3<main || c+2==main;c+=2) joint({c,c+1});
            if (main%2) {
                if (b.flag()) joint({c,c+1,c+2});
                else { joint({c,c+1});mono(c+2); }
            }
        }
    } else if (mode==0) mono(0);
    else if (mode==1 && codec==3) mono(0);
    else if (mode==1 && codec==2) {
        if (b.flag()) {
            layout[0]=framing(b,result.windows[0],base,offsets,hsf,false,&layout[1]);
            result.windows[1]=result.windows[0];
            auto p=parameter(0);
            data(0); data(1);
            fitSide(0,1,p);
        } else {
            info(0,true); info(1,true,false,true);
            data(0); data(1);
        }
    } else if (mode==1) joint({0,1},true);
    else if (mode==2) {
        const bool triple=b.flag();
        require(!separateDialogue || (!codec && triple),Error::unsupported);
        if (triple) joint({0,1,2});
        else { joint({0,1},true); mono(2); }
    } else if (mode==15) {
        mono(0,true);
        mono(1,true);
        for (unsigned i=2;i<24;i+=2) joint({i,i+1});
    } else if (mode<=4 && codec==4) {
        joint({0,1},true);
    } else if (mode<=4 && codec>=2) {
        const bool triple=b.flag();
        if (triple) joint({0,1,2}); else joint({0,1});
        if (codec==2) residual(0,3);
        if (!triple) mono(2);
    } else {
        const auto cfg=b.get(2);
        switch (cfg) {
            case 0:
                if (b.flag()) { joint({0,3}); joint({1,4}); }
                else { joint({0,1}); joint({3,4}); }
                break;
            case 1: joint({0,1,2}); joint({3,4}); break;
            case 2: joint({0,1,3,4}); break;
            case 3: joint({0,1,2,3,4}); break;
        }
        const bool separate=cfg==0 || cfg==2;
        if (separate && immersive) mono(2);
        if (mode>=5 && !immersive && codec==2) {
            residual(mode>=7 && !additionalBase ? 0 : 3,5);
        } else if (mode>=5 && (immersive ? codec!=4 : codec<=1)) {
            const unsigned source=mode>=7 && mode<=10 ? 0 : 3;
            const bool additional=b.flag();
            Layout p[2];
            if (additional) for (unsigned i=0;i<2;++i) p[i]=parameter(source+i);
            joint({5,6});
            if (additional) for (unsigned i=0;i<2;++i) combine(source+i,5+i,p[i]);
        }
        if (separate && !immersive) mono(2);
        if (immersive && codec && reader) {
            result.consumed=b.position();
            const auto end=reader->readExtension(audio,result,base,independent);
            require(end>=b.position());
            b.skip(end-b.position());
        }
        if (immersive && (!codec || (reader && codec<=2))) {
            joint({7,8});
            joint({9,10});
            for (unsigned i=3;i<7;++i) combine(i,i+4,parameter(i),true);
            if (mode>=13) {
                joint({11,12});
                for (unsigned i=0;i<2;++i) combine(i,i+11,parameter(i),true);
            }
        }
    }
    hsf.data.align();
    require(hsf.data.remaining()==0);
    for (unsigned c=0;c<count;++c) if (!ssf[c]) ungroup(layout[c],result.lines[c]);
    result.consumed=b.position();
    if (!immersive && codec && reader)
        result.consumed=reader->readExtension(audio,result,base,independent);
    previous=result.config;
    return result;
}
}
