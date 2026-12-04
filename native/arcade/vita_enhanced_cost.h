#pragma once
#include <array>
#include <cstdint>
#ifdef VR_GXM_STAGE_TRACE
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_thread.h>
struct VitaCpuStages {
    uint64_t record{},sort{},tiles{},hud_main{},hud_worker{},layer_join{},target_wait{};
};
inline VitaCpuStages vita_cpu_stages{};
inline SDL_ThreadID vita_stage_main{};
inline bool vita_stage_active=false;
// The backdrop worker completes before the producer collects this picture.
struct VitaStageTimer {
    uint64_t &total;
    uint64_t start;
    VitaStageTimer(uint64_t &counter,bool active) : total(counter),start(active ? SDL_GetTicksNS() : 0) {}
    ~VitaStageTimer() { if (start) total+=SDL_GetTicksNS()-start; }
};
#endif
struct VitaGxmCost {
    uint32_t serial{};
    uint64_t submit_ns{},fence_ns{};
#ifdef VR_GXM_STAGE_TRACE
    uint64_t scene_begin{},cabinet_fence{},resolve_fence{},panel_fence{};
#endif
};
// One display job can be in flight. The producer reads the previous slot
// after acquiring its latch, while the display worker owns the next slot.
inline std::array<VitaGxmCost,3> vita_gxm_costs{};
extern "C" bool vr_bench_wait_timing;
