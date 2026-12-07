#include "gearbox.h"
#include <math.h>

/* The six transitions at FD380E. Downshifts use the geometry ROM's reciprocal
 * interpolation for the same ratios. The decimal quotients round differently. */
static const float up_ratio[] = {
    0x1.55553ep-1f, 0x1.800022p-1f, 0x1.99999ap-1f,
    0x1.aaaae2p-1f, 0x1.b6db50p-1f, 0x1.bfffdep-1f
};
static const float down_ratio[] = {
    0x1.80001ap+0f, 0x1.55553ap+0f, 0x1.400000p+0f,
    0x1.33330cp+0f, 0x1.2aaac2p+0f, 0x1.24925ep+0f
};

static bool shift_sound(VRGearbox *s, bool suppressed)
{
    if (s->sound_delay) return false;
    s->sound_delay = 16;
    return !suppressed;
}

/* FEDACA (automatic) and FEDBDC (manual), including the downshift rev flare. */
VRShiftEffects vr_gearbox_step(VRGearbox *s, bool manual, int speedometer,
                               bool up, bool down, bool sound_suppressed)
{
    static const int lower[] = {-5000, 7500, 9375, 10500, 11250, 11785, 12187};
    VRShiftEffects effects = {0};
    if (s->shift_ticks < 0) {
        ++s->shift_ticks;
        if (manual) {
            s->rpm = s->downshift_rpm;
            s->downshift_rpm -= 250;
        }
    } else if (s->shift_ticks > 0) --s->shift_ticks;

    if (!manual) {
        s->previous_gear = (uint8_t)s->gear;
        up = speedometer != 0 && s->rpm > 15000 && s->gear < 6;
        down = s->rpm < lower[s->gear];
    }
    if (up) {
        if (s->gear < 6) {
            s->rpm = (int)roundf(s->rpm * up_ratio[s->gear]);
            ++s->gear;
            s->shift_ticks = 8;
        }
    } else if (down && s->gear > 0) {
        --s->gear;
        s->rpm = (int)roundf(s->rpm * down_ratio[s->gear]);
        s->shift_ticks = -8;
        if (manual) s->downshift_rpm = s->rpm + 2000;
        else effects.shift_sound = shift_sound(s, sound_suppressed);
    }
    if (manual && s->rpm > 18000) {
        effects.shift_sound = shift_sound(s, sound_suppressed);
        effects.brake_override = true;
        s->rpm = 18000;
    }
    const int difference = s->rpm - s->tachometer;
    s->tachometer += difference < -512 ? -512 : difference > 512 ? 512 : difference;
    return effects;
}
