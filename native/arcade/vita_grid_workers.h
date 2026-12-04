#ifdef VR_LAN_FRAME_PROFILE
#include "vita_link_profile.h"
#endif
// Contiguous point and quad ranges belong to one object until its viewport drains.
struct GroupGeometry {
    using Point=model1::point_t;
    using Quad=model1::quad_t;
    const float *polygon;
#ifdef __vita__
    const float *packed_positions;
#endif
    const uint16_t *offsets;
    Point *points;
    unsigned vertex_count;
    std::array<float,12> matrix;
    float vx,vy,vz,sine,cosine;
    float zoomx,zoomy,viewx,viewy,ext,scale;
    int xc,yc;
    float incoming_depth;

    void transform(unsigned index,Point &p) const {
        const float *v=polygon+offsets[index];
        const auto &t=matrix;
        const float xx=t[0]*v[0]+t[3]*v[1]+t[6]*v[2]+t[9]+vx;
        p.y=t[1]*v[0]+t[4]*v[1]+t[7]*v[2]+t[10]+vy;
        const float zz=t[2]*v[0]+t[5]*v[1]+t[8]*v[2]+t[11]+vz;
        p.x=cosine*xx-sine*zz;
        p.z=sine*xx+cosine*zz;
    }
    static bool back(const Point &a,const Point &b,const Point &c) {
        const float x1=b.x-a.x,x2=c.x-a.x,y1=b.y-a.y,y2=c.y-a.y,z1=b.z-a.z,z2=c.z-a.z;
        return a.x*(y1*z2-y2*z1)+a.y*(z1*x2-z2*x1)+a.z*(x1*y2-x2*y1)>0;
    }
    static float depth(unsigned mode,const Point &a,const Point &b,const Point &c,const Point &d) {
        float z=a.z;
        if (mode==1) {
            if (b.z<z) z=b.z;
            if (c.z<z) z=c.z;
            if (d.z<z) z=d.z;
        } else {
            if (b.z>z) z=b.z;
            if (c.z>z) z=c.z;
            if (d.z>z) z=d.z;
        }
        return z;
    }
    // Subsequent unqueued objects can consume the depth before this batch runs.
    float final_depth(const VitaModelFace *faces,unsigned count) const {
        for (unsigned i=count;i>0;--i) {
            const auto &f=faces[i-1];
            const unsigned mode=(f.style>>2)&3;
            if (mode!=1 && mode!=2) continue;
            const unsigned indices[]={f.old1,f.old0,f.first,f.second};
            Point p[4];
            for (unsigned n=0;n<4;++n) {
                if (indices[n]<2) p[n]=points[indices[n]];
                else transform(indices[n],p[n]);
            }
            if ((f.style&16) || !back(p[0],p[1],p[2])) return depth(mode,p[0],p[1],p[2],p[3]);
        }
        return incoming_depth;
    }
    template<bool only_visible>
    Quad *prepare_faces(const VitaModelFace *faces,Quad *first,Quad *last) const {
        unsigned transformed=2;
#if defined(__vita__) && defined(__ARM_NEON)
        const VitaMeshTransform transform4(matrix.data(),vx,vy,vz,sine,cosine,true);
        if (packed_positions) transformed+=transform4.apply_packed(packed_positions,points+2,vertex_count-2);
#endif
        const auto project=[&](Point &p) {
            if constexpr (only_visible) {
                if (p.mesh_projected) return;
                p.mesh_projected=true;
            }
            if (p.z>0) {
                p.xx=p.x/p.z; p.yy=p.y/p.z;
                p.fx=(xc+(p.xx*zoomx+viewx)+ext)*scale;
                p.fy=(yc-(p.yy*zoomy+viewy))*scale;
                p.s.x=int32_t(p.fx); p.s.y=int32_t(p.fy);
            } else { p.fx=p.fy=0; p.s.x=p.s.y=0; }
        };
        for (unsigned i=0;i<vertex_count;++i) {
            auto &p=points[i];
            if (i>=transformed) transform(i,p);
            p.mesh_projected=false;
            p.mesh_clip=0xff;
            if constexpr (!only_visible) project(p);
        }
        Quad *out=first;
        float old=incoming_depth;
        for (unsigned i=0;i<unsigned(last-first);++i) {
            const auto &f=faces[i];
            Point &a=points[f.old1],&b=points[f.old0],&c=points[f.first],&d=points[f.second];
            if (!(f.style&16) && back(a,b,c)) continue;
            if constexpr (only_visible) {
                project(a); project(b); project(c); project(d);
            }
            const unsigned mode=(f.style>>2)&3;
            if (mode==1 || mode==2) old=depth(mode,a,b,c,d);
            out->p[0]=&a; out->p[1]=&b; out->p[2]=&c; out->p[3]=&d;
            out->z=mode==3 ? 0.0f : old;
            out->col=int(i);
            out->foreground=false;
            ++out;
        }
        for (auto *q=out;q!=last;++q) q->p[0]=nullptr;
        return out;
    }

    Quad *prepare(const VitaModelFace *faces,Quad *first,Quad *last) const {
#ifdef VR_GXM_VISIBLE_PROJECTION
        // Both cabinet renderers consume the same list of surviving faces.
        return prepare_faces<true>(faces,first,last);
#else
        return prepare_faces<false>(faces,first,last);
#endif
    }
};


#ifdef __vita__
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr/thread.h>
static_assert(sizeof(model1::quad_t)==32 && offsetof(model1::quad_t,col)==20);
#endif
// The main thread emits quads in cabinet order. Their temporary colour is
// the face index until the lighting pass finishes, before sorting or drawing.
struct ModelColourRange {
    GroupGeometry geo;
    model1 *machine;
    model1::quad_t *first, *last;
    const VitaModelFace *program;
    const float *polygon;
    unsigned texture;
    int lightmode, unset_pen;
    float alpha, fade;
    glm::vec3 light, light_from;
    // Rotation loads four lanes at offset 6 on ARM, even for a 3x3 basis.
    std::array<float,10> rotation{}, from{}, to{};
    bool blend, same_rotation, same_light, blink;
    unsigned control;
    void (*shade)(const ModelColourRange &);
};

static unsigned face_fp_mode() {
#if defined(__arm__) && defined(__VFP_FP__)
    uint32_t bits;
    asm volatile("vmrs %0, fpscr" : "=r"(bits));
    return bits & 0x07c09f00u;
#else
    return std::fegetround();
#endif
}
static void set_face_fp_mode(unsigned mode) {
#if defined(__arm__) && defined(__VFP_FP__)
    uint32_t bits;
    asm volatile("vmrs %0, fpscr" : "=r"(bits));
    bits=(bits & ~0x07c09f00u) | mode;
    asm volatile("vmsr fpscr, %0" :: "r"(bits) : "memory");
#else
    std::fesetround(mode);
#endif
}

static bool group_holes=false;
#include <atomic>
#include <SDL3/SDL_atomic.h>
#include <SDL3/SDL_timer.h>

class ModelColourPass {
    static constexpr unsigned chunk_size=4;
    static constexpr unsigned closed=1u<<31;
    static constexpr unsigned launch_weight=512;
    std::array<ModelColourRange,256> ranges_{};
    unsigned count_=0, weight_=0;
    bool attempted_=false;
    alignas(64) std::atomic<unsigned> cursor_{0};
    alignas(64) std::atomic<unsigned> published_{0};
    alignas(64) VitaWorker workers_[2]{VitaWorker{"Grid model worker 1"},VitaWorker{"Grid model worker 2"}};

    struct alignas(64) Lane {
        ModelColourPass *pass;
        unsigned core;
        bool launched=false;
#ifdef __vita__
        int affinity=-1;
#endif
        void operator()() {
#ifdef __vita__
            if (core && affinity<0) {
                const int mask=core==1 ? SCE_KERNEL_CPU_MASK_USER_1 : SCE_KERNEL_CPU_MASK_USER_2;
                const int tid=sceKernelGetThreadId();
                if (sceKernelChangeThreadCpuAffinityMask(tid,mask)>=0) affinity=sceKernelGetThreadCpuAffinityMask(tid);
            }
#endif
            const unsigned saved=face_fp_mode();
            unsigned current=saved;
            for (;;) {
                // One claim owns four consecutive, immutable descriptors. A worker ahead
                // of the producer keeps its ticket until that range is published or closed.
                const unsigned first=pass->cursor_.fetch_add(chunk_size,std::memory_order_relaxed);
                unsigned ready;
                unsigned spins=0;
                for (;;) {
                    ready=pass->published_.load(std::memory_order_acquire);
                    if ((ready & closed) || first+chunk_size<=ready) break;
                    if (++spins==2048) { SDL_Delay(0); spins=0; }
                    else SDL_CPUPauseInstruction();
                }
                const unsigned end=std::min(first+chunk_size,ready & ~closed);
                if (first>=end) break;
                for (unsigned i=first;i<end;++i) {
                    const auto &r=pass->ranges_[i];
                    if (current!=r.control) { set_face_fp_mode(r.control); current=r.control; }
                    r.shade(r);
                }
            }
            if (current!=saved) set_face_fp_mode(saved);
        }
    } lanes_[3]{{this,0},{this,1},{this,2}};
    void place_raster_lane(unsigned core) {
        
        auto &lane=lanes_[core];
        if (lane.affinity<0) {
            const int mask=core==1 ? SCE_KERNEL_CPU_MASK_USER_1 : SCE_KERNEL_CPU_MASK_USER_2;
            const auto tid=sceKernelGetThreadId();
            if (sceKernelChangeThreadCpuAffinityMask(tid,mask)>=0)
                lane.affinity=sceKernelGetThreadCpuAffinityMask(tid);
        }
    }
public:
    void stop() { finish(); for (auto &worker:workers_) worker.stop(); }

    template<class Paint> bool raster_bands(Paint &paint) {
        // A list can also be drawn during recording or diagnostic playback.
        // Only reuse the workers after every model job has been joined.
        if (count_ || attempted_) return false;
#ifdef VR_LAN_FRAME_PROFILE
        struct alignas(64) LaneTime { uint64_t ns; } durations[3]{};
        auto measured_paint=[&](unsigned lane) {
            const uint64_t start=vr_link_sample ? SDL_GetTicksNS() : 0;
            paint(lane);
            if (start) durations[lane].ns=SDL_GetTicksNS()-start;
        };
#else
        auto &measured_paint=paint;
#endif
        auto middle=[&] { place_raster_lane(1); measured_paint(1); };
        auto bottom=[&] { place_raster_lane(2); measured_paint(2); };
        const bool on_middle=workers_[0].start(middle);
        const bool on_bottom=workers_[1].start(bottom);
        measured_paint(0);
        if (!on_middle) measured_paint(1);
        if (!on_bottom) measured_paint(2);
#ifdef VR_LAN_FRAME_PROFILE
        const uint64_t wait_begin=vr_link_sample ? SDL_GetTicksNS() : 0;
#endif
        if (on_middle) workers_[0].wait();
        if (on_bottom) workers_[1].wait();
#ifdef VR_LAN_FRAME_PROFILE
        if (vr_link_sample) {
            vr_link_sample->raster_wait+=SDL_GetTicksNS()-wait_begin;
            for (unsigned i=0;i<3;++i) vr_link_sample->bands[i]+=durations[i].ns;
            ++vr_link_sample->band_passes;
            vr_link_sample->inline_lanes+=unsigned(!on_middle)+unsigned(!on_bottom);
        }
#endif
        return true;
    }

    ModelColourRange &reserve(unsigned weight) {
        if (count_==ranges_.size()) finish();
        weight_+=weight;
        return ranges_[count_++];
    }
    void publish() {
        if (count_%chunk_size) return;
        published_.store(count_,std::memory_order_release);
        if (attempted_ || weight_<launch_weight) return;
        attempted_=true;
        for (unsigned i=1;i<=2;++i) lanes_[i].launched=workers_[i-1].start(lanes_[i]);
    }
    void finish(uint64_t *external_model_ns=nullptr) {
        if (!count_) return;
        const auto close_time=external_model_ns ? SDL_GetTicksNS() : 0;
        published_.store(closed|count_,std::memory_order_release);
        lanes_[0]();
        for (unsigned i=1;i<=2;++i) if (lanes_[i].launched) workers_[i-1].wait();
        if (external_model_ns) *external_model_ns+=SDL_GetTicksNS()-close_time;
        for (auto &lane:lanes_) lane.launched=false;
        attempted_=false;
        count_=weight_=0;
        cursor_.store(0,std::memory_order_relaxed);
        published_.store(0,std::memory_order_relaxed);
    }
};
static ModelColourPass model_colours;
void stop_cabinet_workers() { model_colours.stop(); }
