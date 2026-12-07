#include "motion.h"
#include <fenv.h>
#include <math.h>
#include <string.h>

float vr_heading_sine(const uint32_t *table, uint16_t heading)
{
    unsigned index = heading & 0x3fff;
    if (heading & 0x4000) index = index ? VR_SINE_QUADRANT - index : VR_SINE_QUADRANT - 1;
    uint32_t value = table[index];
    if (heading & 0x8000) value ^= UINT32_C(0x80000000);
    float result;
    memcpy(&result, &value, sizeof(result));
    return result;
}

VRDriveStep vr_drive_step(float speed,float force,float grip,float gear_ratio,uint16_t wheel_phase)
{
    const int previous=fegetround();
    fesetround(FE_TOWARDZERO);
    /* Preserve the separate single-precision results of the TGP FIFO operations. */
    volatile float scaled_force=grip*force;
    volatile float acceleration=0x1.190db8p-16f*scaled_force;
    volatile float next_speed=speed+acceleration;
    if (signbit(next_speed)) next_speed=0;
    volatile float shaft_speed=next_speed*gear_ratio;
    volatile float rpm=0x1.dd770ap+9f*shaft_speed;
    volatile float speedometer=next_speed*0x1.ccccccp+6f;
    fesetround(previous);
    int engine_rpm=rpm<=0 ? 0 : rpm>=18000 ? 18000 : (int)roundf(rpm);
    int kmh=(int)roundf(speedometer);
    int spin=kmh>=122 ? 3900 : kmh*32;
    return (VRDriveStep){acceleration,next_speed,engine_rpm,kmh,(uint16_t)(wheel_phase-spin)};
}

VRDisplacement vr_move(const uint32_t sine[VR_SINE_QUADRANT], uint16_t heading,
                       float distance, float x, float z)
{
    const float horizontal = vr_heading_sine(sine, heading);
    const float forward = vr_heading_sine(sine, (uint16_t)(heading + 0x4000));
    const int previous = fegetround();
    fesetround(FE_TOWARDZERO);
    /* Each result passes through its own binary32 register in the TGP. */
    volatile float dx = distance * horizontal, dz = distance * forward;
    volatile float next_x = x + dx, next_z = z + dz;
    fesetround(previous);
    return (VRDisplacement){dx, dz, next_x, next_z};
}
