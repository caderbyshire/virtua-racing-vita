#ifndef VR_CONTROLS_H
#define VR_CONTROLS_H
#include <stdint.h>

typedef struct {
    int32_t wheel, accelerator, brake;
    int32_t previous_wheel, previous_accelerator, previous_brake;
    int32_t accelerator_pressed, brake_pressed;
} VRControls;

void vr_read_controls(VRControls *state, uint8_t wheel, uint8_t accelerator, uint8_t brake);
#endif
