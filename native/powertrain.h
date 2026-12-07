#ifndef VR_POWERTRAIN_H
#define VR_POWERTRAIN_H
#include "motion.h"
#include <stdbool.h>
typedef struct {
    float pedal[256],torque[2][141],ratio[7],drag[512],two_wheels[512],four_wheels[512],drag_scale[32];
} VRDriveTables;
typedef struct {
    uint8_t accelerator,brake,gear,curve,drag_index,wheels_off;
    bool reduced_drag;
    float resistance;
} VRDriveInputs;
bool vr_read_drive_tables(const char *path,VRDriveTables *tables);
bool vr_powertrain(const VRDriveTables *tables,VRDriveInputs input,VRDriveStep *state);
#endif
