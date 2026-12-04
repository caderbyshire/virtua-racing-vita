#pragma once
#include <bit>
#include <cstdint>

// GLM normalizes with two rounded operations: sqrtf(squared), then 1.0f/root.
// Rigid model transforms most often produce one of these 32 consecutive inputs.
// The caller uses the table only under round-to-nearest.
inline bool vita_light_scale(float squared, float &scale)
{
    static constexpr uint32_t scales[] = {
        0x3f800004u, 0x3f800004u, 0x3f800004u, 0x3f800004u,
        0x3f800003u, 0x3f800003u, 0x3f800003u, 0x3f800003u,
        0x3f800002u, 0x3f800002u, 0x3f800002u, 0x3f800002u,
        0x3f800001u, 0x3f800001u, 0x3f800001u, 0x3f800001u,
        0x3f800000u, 0x3f800000u, 0x3f7ffffeu, 0x3f7ffffeu,
        0x3f7ffffcu, 0x3f7ffffcu, 0x3f7ffffau, 0x3f7ffffau,
        0x3f7ffff8u, 0x3f7ffff8u, 0x3f7ffff6u, 0x3f7ffff6u,
        0x3f7ffff4u, 0x3f7ffff4u, 0x3f7ffff2u, 0x3f7ffff2u,
    };
    const uint32_t index = std::bit_cast<uint32_t>(squared) - 0x3f7ffff0u;
    if (index >= 32) return false;
    scale = std::bit_cast<float>(scales[index]);
    return true;
}
