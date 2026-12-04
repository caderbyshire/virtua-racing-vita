#pragma once
#include <SDL3/SDL_timer.h>
#include <array>
#include <cstdint>

// Main thread only. The raster workers hand their durations back after the join.
struct VitaLinkSample {
    uint64_t net{}, peer_sleep{}, paused{}, board{}, cup{}, draw{}, present{}, submit_ns{}, display_ns{};
    uint64_t raster_wait{}, bands[3]{};
    unsigned lead_hits{}, rx_packets{}, tx_packets{}, rx_bytes{}, tx_bytes{}, peer_waits{}, normal_ticks{}, submitted_polys{}, band_passes{}, inline_lanes{};
    struct View { int left, top, right, bottom; unsigned polygons; };
    std::array<View,32> views{};
    unsigned view_count{}, extra_views{};
    void raster_view(int left,int top,int right,int bottom,unsigned polygons);
};
extern VitaLinkSample *vr_link_sample;
void vr_link_profile_phase(bool racing, bool multiplayer, unsigned course);
void vr_link_profile_submit(uint64_t submitted);
