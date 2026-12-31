#pragma once
#include "bits.hpp"
#include <array>

namespace ac4::detail {
class Prefix {
    struct Node {
        std::array<int,2> child{-1,-1};
        int index{-1};
    };
    std::vector<Node> nodes;
    int count{};
public:
    void init(Bits& b) {
        count=int(b.get(16));
        require(count>=2 && count<=512);
        nodes.clear();
        nodes.emplace_back();
        for (int i=0;i<count;++i) {
            auto width=b.get(8),word=b.get(32);
            require(width && width<=32 && (width==32 || word<(1u<<width)));
            int cur=0;
            while (width) {
                const auto bit=(word>>--width)&1;
                require(nodes[cur].index<0);
                if (nodes[cur].child[bit]<0) {
                    require(nodes.size()<size_t(count)*32+1);
                    nodes[cur].child[bit]=int(nodes.size());
                    nodes.emplace_back();
                }
                cur=nodes[cur].child[bit];
            }
            auto& leaf=nodes[cur];
            require(leaf.index<0 && leaf.child[0]<0 && leaf.child[1]<0);
            leaf.index=i;
        }
    }
    int read(Bits& b,bool delta) const {
        int cur=0;
        require(!nodes.empty());
        while (nodes[cur].index<0) {
            cur=nodes[cur].child[b.get(1)];
            require(cur>=0);
        }
        return nodes[cur].index-(delta?count/2:0);
    }
};
}
