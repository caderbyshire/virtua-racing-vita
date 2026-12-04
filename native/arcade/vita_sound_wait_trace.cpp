#include "vita_sound_wait_trace.h"
#include <SDL3/SDL_timer.h>
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr/thread.h>
#include <psp2/kernel/clib.h>
#include <array>
#include <cstdio>

namespace {
struct Join { unsigned count{}; uint64_t ns{}; };
struct Tick {
    uint64_t number{}, sealed_at{}, tail_start{}, tail_gap{}, tail_ns{}, tail_commit{};
    std::array<Join,5> waits{};
    unsigned phase{}, worker_lines{}, tail_calls{};
    bool picture{}, core_sample{};
    // Only the sound thread writes these, before signalling completion.
    int first_core{-1}, last_core{-1}, affinity{-1}, priority{-1};
    unsigned sampled_jobs{};
};
constexpr unsigned selections=192, drives=384;
std::array<Tick,selections> menu;
std::array<Tick,drives> race;
unsigned menu_used{},race_used{};
bool saved{};
Tick *live{};
SoundWaitSite site{};

bool save()
{
    const char *tmp="ux0:data/virtua-racing/link-wait-0094.tmp";
    FILE *out=fopen(tmp,"wb");
    if (!out) return false;
    fputs("phase,tick,worker_lines,picture_before_join,tail_calls,board_end_to_join_ns,"
          "tail_ns,tail_commit_ns,core_sample,worker_jobs,first_core,last_core,affinity,priority,"
          "other_joins,other_wait_ns,status_joins,status_wait_ns,read_joins,read_wait_ns,"
          "irq_joins,irq_wait_ns,tail_joins,tail_wait_ns\n",out);
    auto write=[&](const auto &rows,unsigned count) {
        for (unsigned i=0;i<count;++i) {
            const Tick &r=rows[i];
            fprintf(out,"%u,%llu,%u,%d,%u,%llu,%llu,%llu,%d,%u,%d,%d,%d,%d",
                    r.phase,(unsigned long long)r.number,r.worker_lines,int(r.picture),r.tail_calls,
                    (unsigned long long)r.tail_gap,(unsigned long long)r.tail_ns,(unsigned long long)r.tail_commit,
                    int(r.core_sample),r.sampled_jobs,r.first_core,r.last_core,r.affinity,r.priority);
            for (const auto &w:r.waits)
                fprintf(out,",%u,%llu",w.count,(unsigned long long)w.ns);
            fputc('\n',out);
        }
    };
    write(menu,menu_used);
    write(race,race_used);
    const bool ok=!ferror(out);
    return fclose(out)==0 && ok && rename(tmp,"ux0:data/virtua-racing/link-wait-0094.csv")==0;
}
}

void vr_sound_trace_reset()
{
    live=nullptr; menu_used=race_used=0; saved=false; site=SoundWaitSite::other;
}

void vr_sound_trace_begin(unsigned phase,uint64_t tick)
{
    // A sealed linked job has been joined at the top of the foreground loop.
    live=nullptr;
    if (saved) return;
    if (race_used==drives) {
        saved=save();
        sceClibPrintf("VR linked sound wait: %s\n",saved?"saved":"write failed");
        return;
    }
    unsigned index;
    if (phase==0x10 && menu_used<selections) {
        index=menu_used++; live=&menu[index];
    } else if (phase==0x14) {
        index=race_used++; live=&race[index];
    } else return;
    *live=Tick{};
    live->number=tick; live->phase=phase;
    live->core_sample=(index%8)<2; // sample a pair of adjacent board ticks in eight
}

SoundWaitScope::SoundWaitScope(SoundWaitSite next) : previous_(site) { site=next; }
SoundWaitScope::~SoundWaitScope() { site=previous_; }

void vr_sound_trace_worker(bool first)
{
    // Job publication and completion semaphores bound this pointer's lifetime.
    if (!live || !live->core_sample) return;
    const int core=sceKernelGetCpuId();
    if (first) {
        if (!live->sampled_jobs) {
            live->first_core=core;
            live->affinity=sceKernelGetThreadCpuAffinityMask(sceKernelGetThreadId());
            live->priority=sceKernelGetThreadCurrentPriority();
        }
        ++live->sampled_jobs;
    } else live->last_core=core;
}

void vr_sound_trace_sealed(unsigned lines)
{
    if (live) { live->worker_lines=lines; live->sealed_at=SDL_GetTicksNS(); }
}
void vr_sound_trace_picture()
{
    if (live && !live->tail_calls) live->picture=true;
}
uint64_t vr_sound_trace_clock() { return live ? SDL_GetTicksNS() : 0; }
void vr_sound_trace_join(uint64_t begin,uint64_t end)
{
    if (!begin) return;
    auto &w=live->waits[static_cast<unsigned>(site)];
    ++w.count; w.ns+=end-begin;
}
void vr_sound_trace_commit(uint64_t begin)
{
    if (begin && site==SoundWaitSite::next_loop) live->tail_commit+=SDL_GetTicksNS()-begin;
}
void vr_sound_trace_tail(bool begin)
{
    if (!live) return;
    if (begin) {
        ++live->tail_calls; site=SoundWaitSite::next_loop;
        live->tail_start=SDL_GetTicksNS();
        live->tail_gap=live->tail_start-live->sealed_at;
    } else {
        live->tail_ns+=SDL_GetTicksNS()-live->tail_start;
        site=SoundWaitSite::other;
    }
}
