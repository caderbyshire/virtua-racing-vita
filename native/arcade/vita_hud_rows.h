#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>

// The cabinet's 496-pixel row has 62 groups of eight. Record opaque and
// mixed groups when a tile changes so unchanged transparent regions cost no blit.
class VitaHudRows {
    static constexpr unsigned width=496, height=384;
    static constexpr uint32_t key=0xff000000;
    struct Row { uint64_t opaque=0, mixed=0; };
    std::array<Row,height> rows{};
    std::array<uint64_t,height/64> visible{};
public:
    void update(const uint32_t *pixels,unsigned first,unsigned after) {
        for (unsigned y=first;y<after;++y) {
            Row row;
            const uint32_t *src=pixels+y*width;
            for (unsigned group=0;group<width/8;++group,src+=8) {
                unsigned mask=0;
                for (unsigned i=0;i<8;++i) mask|=unsigned(src[i]!=key)<<i;
                const uint64_t bit=uint64_t{1}<<group;
                if (mask==255) row.opaque|=bit;
                else if (mask) row.mixed|=bit;
            }
            rows[y]=row;
            const uint64_t bit=uint64_t{1}<<(y%64);
            if (row.opaque || row.mixed) visible[y/64]|=bit;
            else visible[y/64]&=~bit;
        }
    }
    void paint(const uint32_t *pixels,uint32_t *dest) const {
        for (unsigned block=0;block<visible.size();++block) {
            for (uint64_t pending=visible[block];pending;pending&=pending-1) {
                const unsigned y=64*block+std::countr_zero(pending);
                const auto &row=rows[y];
                const uint32_t *src=pixels+y*width;
                uint32_t *out=dest+y*width;
                for (uint64_t solid=row.opaque;solid;) {
                    const unsigned first=std::countr_zero(solid);
                    const unsigned count=std::countr_one(solid>>first);
                    std::memcpy(out+8*first,src+8*first,8*count*sizeof(*out));
                    solid&=~(((uint64_t{1}<<count)-1)<<first);
                }
                for (uint64_t mixed=row.mixed;mixed;mixed&=mixed-1) {
                    const unsigned x=8*std::countr_zero(mixed);
                    for (unsigned i=x;i<x+8;++i) if (src[i]!=key) out[i]=src[i];
                }
            }
        }
    }
};
