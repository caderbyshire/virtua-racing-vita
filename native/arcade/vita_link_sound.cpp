#include "vita_link_sound.h"
#include <array>
#include <cstdio>
#include <psp2/kernel/clib.h>
extern "C" {
#include "../screen.h"
uint64_t vr_link_profile_latch_time(uint32_t *serial);
}

namespace {
constexpr unsigned blocks = 8;
constexpr std::array<bool,blocks> queued{false,true,true,false,true,false,false,true};
struct Block {
    unsigned ticks{}, worker_lines{}, intervals{}, discarded{};
#ifdef VR_LINK_SOUND_CATCHUP_AB
    unsigned skipped{}, continued{}, picture_joins{}, skipped_joins{}, pair_joins{};
    uint64_t picture_join_ns{}, skipped_join_ns{}, pair_join_ns{};
#endif
    uint64_t board_ns{}, tail_wait_ns{}, display_ns{}, draw_ns{};
};
struct Phase {
    unsigned ticks{}, length;
    std::array<Block,blocks> rows{};
};
Phase selection{0,48}, driving{0,192};
Block *current{}, *submitted{}, *latched{}, *tail{};
uint32_t expected_serial{};
uint64_t last_latch{}, submitted_draw{};
bool saved{};
#ifdef VR_LINK_SOUND_CATCHUP_AB
bool drew{}, paired{};
constexpr char file[]="ux0:data/virtua-racing/link-catchup-0094";
constexpr const char *mode(bool trial) { return trial ? "continue" : "single"; }
#else
constexpr char file[]="ux0:data/virtua-racing/link-sound-0093";
constexpr const char *mode(bool trial) { return trial ? "queued" : "direct"; }
#endif

bool save()
{
    char temp[sizeof(file)+4], destination[sizeof(file)+4];
    snprintf(temp,sizeof(temp),"%s.tmp",file);
    snprintf(destination,sizeof(destination),"%s.csv",file);
    FILE *out=fopen(temp,"wb");
    if (!out) return false;
    fputs("phase,block,mode,ticks,worker_lines,board_ns,tail_wait_ns,display_intervals,display_ns,draw_ns,discarded",out);
#ifdef VR_LINK_SOUND_CATCHUP_AB
    fputs(",skipped,continued,picture_joins,picture_join_ns,skipped_joins,skipped_join_ns,pair_joins,pair_join_ns",out);
#endif
    fputc('\n',out);
    for (const Phase *phase : {&selection,&driving}) {
        for (unsigned i=0;i<blocks;++i) {
            const auto &r=phase->rows[i];
            fprintf(out,"%s,%u,%s,%u,%u,%llu,%llu,%u,%llu,%llu,%u",
                    phase==&selection?"selection":"driving",i,mode(queued[i]),r.ticks,r.worker_lines,
                    (unsigned long long)r.board_ns,(unsigned long long)r.tail_wait_ns,r.intervals,
                    (unsigned long long)r.display_ns,(unsigned long long)r.draw_ns,r.discarded);
#ifdef VR_LINK_SOUND_CATCHUP_AB
            fprintf(out,",%u,%u,%u,%llu,%u,%llu,%u,%llu",r.skipped,r.continued,r.picture_joins,
                    (unsigned long long)r.picture_join_ns,r.skipped_joins,(unsigned long long)r.skipped_join_ns,
                    r.pair_joins,(unsigned long long)r.pair_join_ns);
#endif
            fputc('\n',out);
        }
    }
    const bool ok=!ferror(out);
    return fclose(out)==0 && ok && rename(temp,destination)==0;
}
}

extern "C" bool vr_link_sound_tracing()
{
    return current || submitted;
}

void vr_link_sound_reset()
{
    selection={0,48}; driving={0,192}; current=submitted=latched=tail=nullptr;
    expected_serial=0; last_latch=submitted_draw=0; saved=false;
}

bool vr_link_sound_next(unsigned phase)
{
    current=nullptr;
    Phase *p=phase==0x10 ? &selection : phase==0x14 ? &driving : nullptr;
    if (!saved && driving.ticks==blocks*driving.length) {
        saved=save();
        submitted=latched=nullptr;
        sceClibPrintf("VR linked sound timing: %s\n",saved?"saved":"write failed");
    }
    if (!p || saved || p->ticks==blocks*p->length) return false;
    const unsigned block=p->ticks++/p->length;
    current=&p->rows[block];
#ifdef VR_LINK_SOUND_CATCHUP_AB
    // The next join belongs entirely to this block, even across an A/B boundary.
    return queued[block] && p->ticks%p->length!=0;
#else
    return queued[block];
#endif
}

void vr_link_sound_board(uint64_t ns,unsigned worker_lines)
{
    tail=current;
#ifdef VR_LINK_SOUND_CATCHUP_AB
    drew=paired=false;
#endif
    if (current) {
        ++current->ticks;
        current->worker_lines+=worker_lines;
        current->board_ns+=ns;
    }
}
#ifdef VR_LINK_SOUND_CATCHUP_AB
void vr_link_sound_continued(bool continued)
{
    paired=continued;
    if (current && continued) ++current->continued;
}
void vr_link_sound_skipped()
{
    if (current) ++current->skipped;
}
#endif
void vr_link_sound_wait(uint64_t ns)
{
    if (tail) {
        tail->tail_wait_ns+=ns;
#ifdef VR_LINK_SOUND_CATCHUP_AB
        if (drew) { ++tail->picture_joins; tail->picture_join_ns+=ns; }
        else { ++tail->skipped_joins; tail->skipped_join_ns+=ns; }
        if (paired) { ++tail->pair_joins; tail->pair_join_ns+=ns; }
#endif
    }
    tail=nullptr;
}
void vr_link_sound_present(uint64_t draw_ns)
{
#ifdef VR_LINK_SOUND_CATCHUP_AB
    drew=true;
#endif
    if (saved) return;
    uint32_t serial=0;
    const uint64_t now=vr_link_profile_latch_time(&serial);
    if (submitted && now && serial==expected_serial) {
        if (submitted==latched && now>last_latch) {
            ++submitted->intervals;
            submitted->display_ns+=now-last_latch;
            submitted->draw_ns+=submitted_draw;
        } else ++submitted->discarded;
        latched=submitted;
        last_latch=now;
    } else {
        if (submitted) ++submitted->discarded;
        latched=nullptr;
    }
    expected_serial=vr_screen_last_latch().serial+1;
    submitted=current;
    submitted_draw=draw_ns;
}
