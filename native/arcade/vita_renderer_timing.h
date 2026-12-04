#pragma once
#include <array>
#include <cstdint>
#include <span>

// Compare equal numbers of real framebuffer latches in both traversal orders.
// Warm-up pictures absorb the outstanding frame and each renderer's first upload.
class VitaRendererTiming {
public:
    enum class Mode : unsigned { arm_plane, gpu_polygons, cpu_picture, cabinet_polygons };
    static const char *name(Mode m) {
        switch (m) {
        case Mode::arm_plane: return "ARM polygons + GXM";
        case Mode::gpu_polygons: return "GXM panel";
        case Mode::cabinet_polygons: return "GXM cabinet";
        case Mode::cpu_picture: return "CPU";
        }
        return "";
    }
    explicit VitaRendererTiming(bool compare_cabinet=false)
        : order(compare_cabinet ? std::span<const Mode>(cabinet_pair) : std::span<const Mode>(all_modes)) {}
    bool done() const { return leg==order.size(); }
    Mode mode() const { return done() ? winner : order[leg]; }
    void interrupt() { samples=0; have_previous=false; }
    void add(uint32_t serial,uint32_t refresh) {
        if (done() || !serial || (have_previous && serial==previous_serial)) return;
        if (!have_previous || serial-previous_serial!=1) samples=0;
        previous_serial=serial;
        have_previous=true;
        if (++samples==warmup) first=refresh;
        if (samples!=warmup+intervals) return;
        refreshes[unsigned(mode())]+=refresh-first;
        measured[unsigned(mode())]+=intervals;
        ++leg;
        interrupt();
        if (done()) finish();
    }
    void finish() {
        // A short grid may end between trials. Compare only measured intervals.
        leg=order.size();
        for (unsigned i=0;i<refreshes.size();++i) {
            const auto best=unsigned(winner);
            if (measured[i] && (!measured[best] || refreshes[i]*measured[best]<refreshes[best]*measured[i]))
                winner=Mode(i);
        }
    }
    std::array<uint64_t,4> refreshes{};
    std::array<unsigned,4> measured{};
private:
    static constexpr unsigned warmup=3,intervals=12;
    static constexpr std::array all_modes{Mode::cpu_picture,Mode::arm_plane,Mode::cabinet_polygons,Mode::gpu_polygons,
                                      Mode::gpu_polygons,Mode::cabinet_polygons,Mode::arm_plane,Mode::cpu_picture};
    static constexpr std::array cabinet_pair{Mode::cpu_picture,Mode::cabinet_polygons,
                                              Mode::cabinet_polygons,Mode::cpu_picture};
    std::span<const Mode> order;
    Mode winner=Mode::cpu_picture;
    unsigned leg=0,samples=0;
    bool have_previous=false;
    uint32_t first=0,previous_serial=0;
};
