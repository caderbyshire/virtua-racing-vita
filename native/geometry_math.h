#ifndef VR_GEOMETRY_MATH_H
#define VR_GEOMETRY_MATH_H
#include "course.h"
#include <math.h>
#include <string.h>

static inline uint32_t vr_float_bits(float value)
{
    uint32_t word;
    memcpy(&word, &value, sizeof(word));
    return word;
}
static inline float vr_bits_float(uint32_t word)
{
    float value;
    memcpy(&value, &word, sizeof(value));
    return value;
}

/* Each ROM pair is a slope and intercept. Intermediate products round to
 * binary32 before subtraction, including when the caller runs on ARM. */
static inline float vr_reciprocal(const uint32_t *table, float divisor)
{
    uint32_t v=vr_float_bits(divisor), sign=v&0x80000000u;
    unsigned i=(v>>9)&0x3ffe;
    uint32_t exponent=(127u-((v>>23)&255))<<23;
    float slope=vr_bits_float((table[i]+exponent)^sign);
    float intercept=vr_bits_float((table[i+1]+exponent)^sign);
    float normalized=vr_bits_float((v&0x807fffffu)|0x3f800000u);
    return intercept-normalized*fabsf(slope);
}

static inline bool vr_quad_contains(const VRPoint *corners,float x,float z)
{
    for (int i=0;i<4;++i) {
        VRPoint a=corners[i], b=corners[(i+1)&3];
        float edge=z*a.x-x*a.z-z*b.x+x*b.z-b.z*a.x+b.x*a.z;
        if (edge<0) return false;
    }
    return true;
}

static inline float vr_quad_height(const uint32_t *reciprocal,const VRPoint *corners,float x,float z)
{
    VRPoint a=corners[0], b=corners[1], c=corners[2];
    float bx=b.x-c.x,bz=b.z-c.z,ax=a.x-c.x,az=a.z-c.z,px=x-c.x,pz=z-c.z;
    float wb=az!=0 ? (az*px-pz*ax)*vr_reciprocal(reciprocal,az*bx-bz*ax) : pz*vr_reciprocal(reciprocal,bz);
    float wa=ax!=0 ? (px-bx*wb)*vr_reciprocal(reciprocal,ax) : (pz*bx-px*bz)*vr_reciprocal(reciprocal,az*bx);
    if ((vr_float_bits(wa)|vr_float_bits(wb))>UINT32_C(0x80000000)) { b=c; c=corners[3]; }
    bx=b.x-a.x; bz=b.z-a.z;
    float by=b.y-a.y,cx=c.x-a.x,cy=c.y-a.y,cz=c.z-a.z;
    float nx=by*cz-cy*bz,ny=bz*cx-cz*bx,nz=bx*cy-cx*by;
    if (ny==0) return -0.1f;
    float numerator=nx*x+nz*z-nx*a.x-ny*a.y-nz*a.z;
    return -(numerator*vr_reciprocal(reciprocal,ny));
}
#endif
