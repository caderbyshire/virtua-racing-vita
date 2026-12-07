#ifndef VR_GEARBOX_H
#define VR_GEARBOX_H
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int gear, rpm, tachometer, downshift_rpm;
    int8_t shift_ticks;
    uint8_t previous_gear, sound_delay;
} VRGearbox;

typedef struct {
    bool shift_sound, brake_override;
} VRShiftEffects;

/* One original car update. Button arguments are rising edges from the shifter. */
VRShiftEffects vr_gearbox_step(VRGearbox *state, bool manual, int speedometer,
                               bool up, bool down, bool sound_suppressed);
#endif
