#pragma once
#include <array>
#include <cstdint>

// Polygon edges start at whole pixels in 16.16 coordinates. Store their
// signed, truncated quotients in read-only data for the Cortex-A9.
inline int32_t vita_edge_slope(int32_t dx_fixed, int32_t dy)
{
    static constexpr auto slopes = [] {
        std::array<std::array<int32_t, 64>, 32> table{};
        for (int height = 1; height < 32; ++height)
            for (int dx = -32; dx < 32; ++dx)
                table[height][dx + 32] = (dx * 65536) / -height;
        return table;
    }();
    const unsigned column = unsigned(dx_fixed >> 16) + 32;
    const unsigned height = 0u - unsigned(dy);
    if (column < 64 && height - 1 < 31) return slopes[height][column];
    return dx_fixed / dy;
}
