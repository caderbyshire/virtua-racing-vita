#pragma once

#include "vita_worker.h"
#include <array>
#include <cstdint>

// Project contiguous ROM vertex ranges alongside the original ordered face walk.
// Rasterization and arena reuse both wait for every range in the current draw.
template<class Point> class VitaProjectionQueue {
public:
    struct Camera {
        int xc,yc;
        float zoomx,zoomy,viewx,viewy,ext,scale;
    };
private:
    static uint32_t fp_control() {
#if defined(__arm__) && defined(__VFP_FP__)
        uint32_t state;
        asm volatile("vmrs %0, fpscr" : "=r"(state));
        return state & 0x07c09f00u;
#else
        return 0;
#endif
    }
    static void fp_control(uint32_t value) {
#if defined(__arm__) && defined(__VFP_FP__)
        uint32_t state;
        asm volatile("vmrs %0, fpscr" : "=r"(state));
        state=(state & ~0x07c09f00u) | value;
        asm volatile("vmsr fpscr, %0" :: "r"(state) : "memory");
#endif
    }
    struct Range {
        Point *first;
        unsigned count;
        Camera view;
        uint32_t control;
    };
    struct Batch {
        std::array<Range,32> ranges;
        unsigned size=0,vertices=0;
        void operator()() {
            const uint32_t saved=fp_control();
            uint32_t current=saved;
            for (unsigned i=0;i<size;++i) {
                const auto &range=ranges[i];
                if (range.control!=current) { current=range.control; fp_control(current); }
                const auto &v=range.view;
                for (Point *p=range.first;p!=range.first+range.count;++p) {
                    if (p->z>0) {
                        p->xx=p->x/p->z;
                        p->yy=p->y/p->z;
                        p->fx=(v.xc+(p->xx*v.zoomx+v.viewx)+v.ext)*v.scale;
                        p->fy=(v.yc-(p->yy*v.zoomy+v.viewy))*v.scale;
                        p->s.x=int32_t(p->fx);
                        p->s.y=int32_t(p->fy);
                    } else {
                        p->fx=p->fy=0;
                        p->s.x=p->s.y=0;
                    }
                }
            }
            if (current!=saved) fp_control(saved);
        }
        void clear() { size=vertices=0; }
    };
    VitaWorker worker_{"Arcade vertex projection"};
    Batch batches_[2];
    unsigned active_=0;
    bool running_=false;

    void dispatch() {
        auto &ready=batches_[active_];
        if (running_ && worker_.try_wait()) running_=false;
        if (!running_ && worker_.start(ready)) {
            active_^=1;
            running_=true;
        } else ready();
        batches_[active_].clear();
    }
public:
    ~VitaProjectionQueue() { finish(); }
    void add(Point *points,unsigned count,Camera view) {
        auto &batch=batches_[active_];
        batch.ranges[batch.size++]={points,count,view,fp_control()};
        batch.vertices+=count;
        if (batch.vertices>=192 || batch.size==batch.ranges.size()) dispatch();
    }
    void finish() {
        auto &tail=batches_[active_];
        if (tail.size) { tail(); tail.clear(); }
        if (running_) { worker_.wait(); running_=false; }
    }
};
