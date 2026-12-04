#pragma once
#include <SDL3/SDL_timer.h>
#include <cstdint>

class model1;

// Written only by the thread advancing the board. Sound time is the time the
// producer spends queuing or running a scanline, including any wait there.
struct VitaBoardTick {
    uint64_t tick{}, board_ns{}, cpu_ns{}, io_ns{}, sound_ns{}, capture_ns{}, exchange_ns{}, list_ns{};
    uint64_t granted_cycles{}, geometry{};
    unsigned phase{}, lines{}, samples{}, queued{}, direct{}, exchanges{};
    int offset{-1};
    bool timed() const { return offset >= 0; }
};
inline constexpr auto vr_tick_solo_path = "ux0:data/virtua-racing/board-ticks-0093-solo.csv";
extern VitaBoardTick *vr_board_tick;
void vr_tick_begin(model1 &machine, bool linked);
void vr_tick_end(model1 &machine);
