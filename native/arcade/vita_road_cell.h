#pragma once
#include <bit>
#include <cmath>
#include <cstdint>

// The road table covers a repeating 128 by 128 grid of 16-unit cells.
// Both cabinet conversions use the V60's rounding mode before wrapping.
inline bool vr_road_cell(uint32_t x_bits,uint32_t z_bits,unsigned mode,
                         uint32_t &cell,uint32_t &row,uint32_t &rounded_z)
{
    const float x=std::bit_cast<float>(x_bits),z=std::bit_cast<float>(z_bits);
    if (!(std::fabs(x)<2147483648.0f && std::fabs(z)<2147483648.0f)) return false;
    const auto convert=[mode](float value) -> uint32_t {
        switch (mode&7) {
        case 0: return static_cast<int32_t>(std::round(value));
        case 1: return static_cast<int32_t>(std::floor(value));
        case 2: return static_cast<int32_t>(std::ceil(value));
        default: return static_cast<int32_t>(value);
        }
    };
    rounded_z=convert(z);
    row=(((rounded_z+1024u)>>4)&127u)<<7;
    cell=row+(((convert(x)+1024u)>>4)&127u);
    return true;
}
