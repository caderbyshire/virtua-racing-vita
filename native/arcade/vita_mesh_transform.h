#pragma once
#include <arm_neon.h>
#include <cstdint>
#include <cstring>

// The three lanes compute the same left-associated scalar products as the
// cabinet view. Together with the ROM vertex bounds, these matrix bounds keep
// finite products and sums normal, even after cancellation.
class VitaMeshRotation {
    float32x4_t column[3]{};
    bool enabled=false;
public:
    bool available() const { return enabled; }
    static uint32_t word(float x) {
        uint32_t result;
        std::memcpy(&result,&x,sizeof result);
        return result;
    }
    static bool bounded(float x) {
        const uint32_t magnitude=word(x)&0x7fffffff;
        return !magnitude || (magnitude>=0x26800000 && magnitude<=0x49800000);
    }
    VitaMeshRotation(const float *matrix,bool nearest) {
        if (!nearest || !matrix) return;
        for (unsigned i=0;i<9;++i) if (!bounded(matrix[i])) return;
        for (int i=0;i<3;++i) column[i]=vld1q_f32(matrix+3*i);
        enabled=true;
    }
    bool evaluate(const float *v,bool safe,float32x4_t &p) const {
        if (!enabled || !safe) return false;
        p=vmulq_n_f32(column[0],v[0]);
        p=vaddq_f32(p,vmulq_n_f32(column[1],v[1]));
        p=vaddq_f32(p,vmulq_n_f32(column[2],v[2]));
        return true;
    }
    static void unpack(float32x4_t p,float &x,float &y,float &z) {
        x=vgetq_lane_f32(p,0); y=vgetq_lane_f32(p,1); z=vgetq_lane_f32(p,2);
    }
    bool apply(const float *v,bool safe,float &x,float &y,float &z) const {
        float32x4_t p;
        if (!evaluate(v,safe,p)) return false;
        unpack(p,x,y,z);
        return true;
    }
};

class VitaMeshTransform {
    float32x4_t offset{};
    const float *basis=nullptr;
    bool enabled=false;
public:
    VitaMeshRotation rotation;
    VitaMeshTransform(const float *matrix,float vx,float vy,float vz,float sine,float cosine,bool nearest)
        : rotation(matrix,nearest) {
        if (!nearest || (rotation.word(vx)|rotation.word(vy)|rotation.word(vz)|rotation.word(sine)) || cosine!=1.0f)
            return;
        for (int i=9;i<12;++i) if (!rotation.bounded(matrix[i])) return;
        offset=vcombine_f32(vld1_f32(matrix+9),vdup_n_f32(matrix[11]));
        enabled=true;
        if (rotation.available()) basis=matrix;
    }

    // Four neighbouring lanes are independent cabinet vertices. Keep the
    // original product and add order for every component, including +0.
    template<class Point> unsigned apply_packed(const float *source, Point *out, unsigned count) const {
        if (!basis) return 0;
        unsigned done=0;
        for (; done+4<=count; done+=4,source+=12) {
            const auto x=vld1q_f32(source), y=vld1q_f32(source+4), z=vld1q_f32(source+8);
            float32x4x3_t xyz;
            // Each output axis has its own four-lane accumulator.
            #pragma GCC unroll 3
            for (int axis=0;axis<3;++axis) {
                auto sum=vmulq_n_f32(x,basis[axis]);
                sum=vaddq_f32(sum,vmulq_n_f32(y,basis[3+axis]));
                sum=vaddq_f32(sum,vmulq_n_f32(z,basis[6+axis]));
                sum=vaddq_f32(sum,vdupq_n_f32(basis[9+axis]));
                xyz.val[axis]=vaddq_f32(sum,vdupq_n_f32(0.0f));
            }
            auto store=[&]<int lane>() {
                Point &p=out[done+lane];
                vst3q_lane_f32(&p.x,xyz,lane);
                p.mesh_projected=false;
                p.mesh_clip=0xff;
            };
            store.template operator()<0>(); store.template operator()<1>();
            store.template operator()<2>(); store.template operator()<3>();
        }
        return done;
    }

    bool apply(const float *v,float &x,float &y,float &z,bool safe_vertex) const {
        float32x4_t p;
        if (!enabled || !rotation.evaluate(v,safe_vertex,p)) return false;
        p=vaddq_f32(p,offset);
        // The reference adds positive zero before the identity view rotation.
        rotation.unpack(vaddq_f32(p,vdupq_n_f32(0.0f)),x,y,z);
        return true;
    }
};

// Test all four clipping planes together. Each plane's product with z must
// be normal, so flushing a tiny x or y cannot change a comparison.
class VitaClipPlanes {
    float32x4_t slopes{};
    bool enabled=false;
public:
    VitaClipPlanes(float bottom,float top,float left,float right,bool nearest) {
        const float planes[]={bottom,-top,-left,right};
        if (!nearest) return;
        for (float plane : planes) {
            const uint32_t magnitude=VitaMeshRotation::word(plane)&0x7fffffffu;
            if (magnitude<0x35800000u || magnitude>0x49800000u) return;
        }
        slopes=vld1q_f32(planes);
        enabled=true;
    }
    bool classify(float x,float y,float z,uint8_t &code) const {
        const uint32_t depth=VitaMeshRotation::word(z)&0x7fffffffu;
        if (!enabled || depth<0x26800000u || depth>0x58800000u) return false;
        const uint32_t signs[]={0,0x80000000u,0x80000000u,0};
        const uint32_t weights[]={1,2,4,8};
        const auto xy=vcombine_f32(vdup_n_f32(y),vdup_n_f32(x));
        const auto signed_xy=vreinterpretq_f32_u32(veorq_u32(vreinterpretq_u32_f32(xy),vld1q_u32(signs)));
        const auto mask=vcgtq_f32(signed_xy,vmulq_n_f32(slopes,z));
        const auto bits=vandq_u32(mask,vld1q_u32(weights));
        const auto halves=vorr_u32(vget_low_u32(bits),vget_high_u32(bits));
        code=uint8_t(vget_lane_u32(vpadd_u32(halves,halves),0));
        return true;
    }
};
