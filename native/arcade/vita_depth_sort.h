#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <utility>

namespace vita_depth_sort {
template<class Counts>
void make_offsets(Counts &counts,unsigned first=0)
{
    uint32_t next=0;
    const auto prefix=[&](unsigned begin,unsigned end) {
        for (unsigned i=begin;i<end;++i) {
            const auto size=counts[i];
            counts[i]=next;
            next+=size;
        }
    };
    prefix(first,counts.size());
    prefix(0,first);
}

template<unsigned shift,class Item>
unsigned digit(const Item &item)
{
    if constexpr (shift==27)
        return (item.key>>27) | ((item.index>>31)<<5);
    return (item.key>>shift)&511u;
}

template<unsigned shift,class Counts,class Item,class Store>
void scatter(Counts &counts,const Item *items,unsigned count,Store store,unsigned first=0)
{
    make_offsets(counts,first);
    for (unsigned i=0;i<count;++i)
        store(counts[digit<shift>(items[i])]++,items[i]);
}

// Stable far-to-near order, with foreground last. Racing batches usually span
// at most 512 consecutive high digits. Starting the last pass at the lowest
// occupied digit then covers the full depth range, even across a bin wrap.
// Signed zero depths tie. Callers handle nonfinite depths.
template<class Quad,class Scratch>
bool order(Quad *quads,Quad **output,unsigned count,Scratch &first,Scratch &second)
{
    if (!count) return true;
    first.resize(count);
    second.resize(count);
    auto *from=first.data(), *to=second.data();
    std::array<uint32_t,512> low{},middle{},high{};
    uint32_t min_high=UINT32_MAX,max_high=0;
    for (unsigned i=0;i<count;++i) {
        const uint32_t bits=std::bit_cast<uint32_t>(quads[i].z);
        const uint32_t magnitude=bits & 0x7fffffffu;
        if (magnitude>=0x7f800000u) return false;
        const uint32_t key=!magnitude ? 0x7fffffffu : (bits>>31 ? bits : bits^0x7fffffffu);
        const uint32_t fg=uint32_t(quads[i].foreground);
        const unsigned upper=(key>>18) | (fg<<14);
        min_high=std::min(min_high,upper);
        max_high=std::max(max_high,upper);
        from[i]={key,i | (fg<<31)};
        ++low[key&511];
        ++middle[(key>>9)&511];
        ++high[upper&511];
    }
    const auto items=[&](unsigned slot,const auto &item) { to[slot]=item; };
    const auto pointers=[&](unsigned slot,const auto &item) { output[slot]=quads+(item.index&0x7fffffffu); };
    if (low[digit<0>(from[0])]!=count) {
        scatter<0>(low,from,count,items);
        std::swap(from,to);
    }
    if (middle[digit<9>(from[0])]!=count) {
        scatter<9>(middle,from,count,items);
        std::swap(from,to);
    }
    if (max_high-min_high<high.size()) {
        if (min_high!=max_high) {
            scatter<18>(high,from,count,pointers,min_high&511);
        } else {
            for (unsigned i=0;i<count;++i) pointers(i,from[i]);
        }
    } else {
        // A wide depth range or a separate foreground group needs the high six bits.
        std::array<uint32_t,64> top{};
        for (unsigned i=0;i<count;++i) ++top[digit<27>(from[i])];
        if (high[digit<18>(from[0])]!=count) {
            scatter<18>(high,from,count,items);
            std::swap(from,to);
        }
        scatter<27>(top,from,count,pointers);
    }
    return true;
}
}
