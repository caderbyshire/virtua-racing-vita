#ifndef VR_PACING_H
#define VR_PACING_H
#include <stdbool.h>
#include <stdint.h>

enum { VR_PACING_INTERVALS = 600 };
typedef struct {
    bool started;
    uint32_t next;
} VRHalfRate;

/* Sample at board-tick entry. A slow picture may miss a slot, but it never
   changes the panel's two-refresh cadence or consumes a future slot. */
static inline bool vr_half_rate_picture(VRHalfRate *p, uint32_t refresh, uint32_t *submit_after)
{
    if (p->started && (int32_t)(refresh - p->next) < 0) return false;
    uint32_t slot = p->started ? refresh - ((refresh - p->next) & 1u) : refresh;
    p->started = true;
    p->next = slot + 2;
    /* Pick the newest board tick after slot opens. Give it up to a further
       two refreshes to draw, then queue at NEXTFRAME on a common phase. */
    *submit_after = slot + 2;
    return true;
}

typedef struct {
    bool active, started, continuous;
    unsigned frames, errors;
    uint32_t previous, longest;
    uint64_t missed, first_ns, last_ns;
    unsigned target_gap, early;
} VRPacing;

/* Supply the display's vblank count after each framebuffer latch. */
static inline void vr_pacing_sample(VRPacing *p, uint32_t refresh, uint64_t now_ns, bool latched)
{
    if (!p->active) return;
    if (!latched) ++p->errors;
    if (p->started) {
        uint32_t gap = refresh - p->previous;
        if (!gap || now_ns <= p->last_ns) ++p->errors;
        unsigned target = p->target_gap ? p->target_gap : 1;
        if (gap > target) p->missed += gap - target;
        if (gap < target) ++p->early;
        if (gap > p->longest) p->longest = gap;
        ++p->frames;
        if (!p->continuous && p->frames == VR_PACING_INTERVALS) p->active = false;
    } else {
        p->started = true;
        p->first_ns = now_ns;
    }
    p->last_ns = now_ns;
    p->previous = refresh;
}
#endif
