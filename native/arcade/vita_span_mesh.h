#pragma once
#include "src/gpu/gpu3d.h"

// Consecutive integer spans with the same edge increments form one trapezoid.
// At the centre of each row the two edges are the first and past-last pixel.
// A tip that would cross at a boundary is emitted as a one-row rectangle.
template<class Emit>
bool vita_span_mesh(const gpu3d_span *spans, size_t count, size_t polygons,
                    int width, int height, Emit emit)
{
    size_t i=0;
    while (i<count) {
        const auto &s=spans[i++];
        if (s.xa>s.xb) continue;
        const auto valid=[&](const gpu3d_span &r) {
            return r.poly<polygons && r.y>=0 && r.y<height && r.xa>=0 && r.xb<width;
        };
        if (!valid(s)) return false;
        int left_step=0, right_step=0;
        size_t end=i;
        if (end<count && spans[end].poly==s.poly && spans[end].y==s.y+1 &&
                spans[end].xa<=spans[end].xb && valid(spans[end])) {
            left_step=spans[end].xa-s.xa;
            right_step=spans[end].xb-s.xb;
            int left=s.xa, right=s.xb, y=s.y;
            while (end<count) {
                const auto &n=spans[end];
                if (n.poly!=s.poly || n.y!=y+1 || n.y>=height || n.xa<0 || n.xb>=width ||
                    n.xa>n.xb || n.xa-left!=left_step || n.xb-right!=right_step) break;
                left=n.xa; right=n.xb; y=n.y;
                ++end;
            }
            if (2*(s.xb-s.xa+1)<right_step-left_step ||
                2*(right-left+1)<left_step-right_step) {
                end=i;
                left_step=right_step=0;
            }
        }
        const auto &last=spans[end-1];
        if (!emit(s.poly,float(s.y),float(last.y+1),
                  s.xa-0.5f*left_step,s.xb+1-0.5f*right_step,
                  last.xa+0.5f*left_step,last.xb+1+0.5f*right_step)) return false;
        i=end;
    }
    return true;
}
