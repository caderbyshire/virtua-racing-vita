#include "vita_tick_profile.h"
#include "src/machine/model1.h"
#include <array>
#include <cstdio>
#include <psp2/kernel/clib.h>

VitaBoardTick *vr_board_tick{};
namespace {
constexpr unsigned window = 256;
struct Run {
    std::array<std::array<VitaBoardTick,window>,2> rows{};
    unsigned used[2]{};
    bool saved{};
};
Run runs[2];
bool linked;
uint64_t start, initial_commands;

bool save(const Run &run)
{
    const char *path = linked ? "ux0:data/virtua-racing/board-ticks-0093-lan.csv" : vr_tick_solo_path;
    const char *temp = linked ? "ux0:data/virtua-racing/board-ticks-0093-lan.tmp" :
                                "ux0:data/virtua-racing/board-ticks-0093-solo.tmp";
    FILE *out = fopen(temp,"wb");
    if (!out) return false;
    fputs("phase,tick,offset,lines,samples,granted_cycles,geometry,queued_lines,direct_lines,exchanges,board_ns,"
          "sample_cpu_ns,sample_io_ns,sample_sound_ns,list_ns,capture_ns,exchange_ns\n",out);
    for (unsigned phase=0;phase<2;++phase) {
        for (unsigned i=0;i<run.used[phase];++i) {
            const auto &s = run.rows[phase][i];
            fprintf(out,"%u,%llu,%d,%u,%u,%llu,%llu,%u,%u,%u,%llu,%llu,%llu,%llu,%llu,%llu,%llu\n",
                s.phase,(unsigned long long)s.tick,s.offset,s.lines,s.samples,(unsigned long long)s.granted_cycles,
                (unsigned long long)s.geometry,s.queued,s.direct,s.exchanges,(unsigned long long)s.board_ns,
                (unsigned long long)s.cpu_ns,(unsigned long long)s.io_ns,(unsigned long long)s.sound_ns,
                (unsigned long long)s.list_ns,(unsigned long long)s.capture_ns,(unsigned long long)s.exchange_ns);
        }
    }
    const bool written = !ferror(out);
    return fclose(out)==0 && written && rename(temp,path)==0;
}
}

void vr_tick_begin(model1 &machine, bool multiplayer)
{
    linked = multiplayer;
    auto &run = runs[linked];
    const unsigned phase = machine.work_ram()[0x1138];
    if (run.saved || (phase!=0x10 && phase!=0x14)) return;
    const unsigned group = phase==0x14;
    const unsigned visit = run.used[group];
    if (visit==window) return;
    auto &sample = run.rows[group][visit];
    sample.phase = phase;
    sample.tick = machine.frame_number();
    // Adjacent odd/even pairs alternate between control and sampled ticks.
    // Each pair of sampled ticks visits 53 lines at a different offset.
    sample.offset = (visit & 2) ? int((visit/4)%8) : -1;
    uint64_t firmware = 0;
    machine.racing_geometry_counts(initial_commands,firmware);
    vr_board_tick = &sample;
    start = SDL_GetTicksNS();
}

void vr_tick_end(model1 &machine)
{
    auto *s = vr_board_tick;
    if (!s) return;
    s->board_ns = SDL_GetTicksNS()-start;
    vr_board_tick = nullptr;
    uint64_t native=0, firmware=0;
    machine.racing_geometry_counts(native,firmware);
    s->geometry = native-initial_commands;
    auto &run = runs[linked];
    ++run.used[s->phase==0x14];
    if (run.used[1]==window) {
        run.saved = save(run);
        sceClibPrintf("VR board ticks: %s selection=%u driving=%u %s\n",
                      linked?"LAN":"solo",run.used[0],run.used[1],run.saved?"saved":"write failed");
    }
}
