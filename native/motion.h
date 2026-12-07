#ifndef VR_MOTION_H
#define VR_MOTION_H
#include <stdint.h>
enum { VR_SINE_QUADRANT = 16384 };
typedef struct { float dx, dz, x, z; } VRDisplacement;
/* First 16,384 words of the verified geometry lookup-table ROM, in host
 * byte order. One full turn is 65,536 heading units. */
float vr_heading_sine(const uint32_t *table,uint16_t heading);
VRDisplacement vr_move(const uint32_t sine[VR_SINE_QUADRANT], uint16_t heading,
                       float distance, float x, float z);
typedef struct {
    float acceleration, speed;
    int rpm, kilometres_per_hour;
    uint16_t wheel_phase;
} VRDriveStep;
/* The force term and grip multiplier arrive from earlier drivetrain routines.
 * The caller supplies the selected ratio from the ROM's FD37BA table. */
VRDriveStep vr_drive_step(float speed, float force, float grip, float gear_ratio, uint16_t wheel_phase);
#endif
