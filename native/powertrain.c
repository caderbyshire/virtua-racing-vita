#include "powertrain.h"
#include <fenv.h>
#include <stdio.h>

bool vr_read_drive_tables(const char *path,VRDriveTables *t)
{
    _Static_assert(sizeof(VRDriveTables)==8452,"Drive table layout");
    if (!path || !t) return false;
    FILE *f=fopen(path,"rb");
    if (!f) return false;
    bool ok=fread(t,1,sizeof(*t),f)==sizeof(*t) && fgetc(f)==EOF && !ferror(f);
    fclose(f);
    if (!ok) return false;
    const uint8_t *raw=(const uint8_t *)t;
    uint32_t hash=2166136261u;
    for (size_t i=0;i<sizeof(*t);i++) hash=(hash^raw[i])*16777619u;
    return hash==UINT32_C(0x8fa00bfd);
}

bool vr_powertrain(const VRDriveTables *t,VRDriveInputs in,VRDriveStep *s)
{
    if (!t || !s || in.gear>=7 || in.curve>1 || in.drag_index>=32 || in.wheels_off>4 ||
        s->kilometres_per_hour<0 || s->kilometres_per_hour>=512 || s->rpm<0 || s->rpm>18000)
        return false;
    const int previous=fegetround();
    fesetround(FE_TOWARDZERO);
    int kmh=s->kilometres_per_hour;
    volatile float throttle=1.7f*t->pedal[in.accelerator];
    throttle=throttle-0.7f;
    volatile float torque=t->torque[in.curve][s->rpm>>7]*t->ratio[in.gear];
    volatile float force=throttle*torque;
    volatile float drag=t->drag_scale[in.drag_index]*t->drag[kmh];
    if (in.reduced_drag) drag=0.7f*drag;
    force=force-drag;
    force=force-in.resistance;
    float surface_drag=in.wheels_off==0 ? 0.0f : (in.wheels_off<=2 ? t->two_wheels[kmh] : t->four_wheels[kmh]);
    force=force-surface_drag;
    volatile float braking=t->pedal[in.brake]*1820.0f;
    force=force-braking;
    volatile float grip=1.0f;
    if (force<=-1820.0f) force=-1820.0f;
    else if (force>1040.0f) {
        volatile float over=force-1040.0f;
        over=0x1.f81f72p-11f*over; /* 3A7C0FB9 */
        grip=1.0f-over;
        if (grip<0.5f) grip=0.5f;
    }
    *s=vr_drive_step(s->speed,force,grip,t->ratio[in.gear],s->wheel_phase);
    fesetround(previous);
    return true;
}
