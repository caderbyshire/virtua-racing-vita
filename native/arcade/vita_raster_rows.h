#pragma once
#include <algorithm>
#include <bit>
#include <cstdint>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

// The cabinet includes both ends of each span. Checker rows leave every
// other pixel untouched, including artwork from earlier polygons.
struct VitaRasterInk {
    uint32_t colour;
#ifdef __ARM_NEON
    uint32x4_t four;
    explicit VitaRasterInk(uint32_t c) : colour(c),four(vdupq_n_u32(c)) {}
#else
    explicit VitaRasterInk(uint32_t c) : colour(c) {}
#endif

    void solid(uint32_t *pixel,int n) const {
#ifdef __ARM_NEON
        if (n>=4) {
            uint32_t *last=pixel+n-4;
            while (n>=16) {
                vst1q_u32(pixel,four); vst1q_u32(pixel+4,four);
                vst1q_u32(pixel+8,four); vst1q_u32(pixel+12,four);
                pixel+=16; n-=16;
            }
            while (n>=4) { vst1q_u32(pixel,four); pixel+=4; n-=4; }
            if (n) vst1q_u32(last,four);
            return;
        }
#endif
        std::fill_n(pixel,n,colour);
    }

    template<bool checker>
    void span(uint32_t *row,int y,int left,int right) const {
        if constexpr (checker) {
            left+=(left^y)&1;
            for (;left+6<=right;left+=8) {
                row[left]=colour; row[left+2]=colour;
                row[left+4]=colour; row[left+6]=colour;
            }
            for (;left<=right;left+=2) row[left]=colour;
        } else if (left<=right) solid(row+left,right-left+1);
    }

    template<bool checker>
    void slope(uint32_t *pixels,int pitch,int y,int end,uint32_t left,uint32_t right,
               uint32_t dl,uint32_t dr,int clip_left,int clip_right) const {
        for (;y<end;++y,left+=dl,right+=dr,pixels+=pitch) {
            const int a=std::max(std::bit_cast<int32_t>(left)>>16,clip_left);
            const int b=std::min(std::bit_cast<int32_t>(right)>>16,clip_right);
            span<checker>(pixels,y,a,b);
        }
    }
};
