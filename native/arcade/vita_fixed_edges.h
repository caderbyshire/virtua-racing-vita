#pragma once
#include "src/gpu/gpu3d.h"
#include "vita_span_mesh.h"
#include "vita_integer_edges.h"
#include <span>
#include <algorithm>
#include <bit>
#include <cstdint>

// Move both edges by a constant fraction so each hardware pixel centre falls
// on the same side as the 16.16 arcade filler. A group ends before that
// offset could make an arcade pixel centre ambiguous on the target rasterizer.
template<class Emit>
bool vita_fixed_edge(const gpu3d_edge &e,int width,int height,int max_fraction_range,Emit emit)
{
    if (e.y0<0 || e.y1>height || e.y1<=e.y0 || e.clip0<0 || e.clip1>=width) return false;
    if (e.clip0>e.clip1) return true;
    constexpr int one=1<<16;
    struct Row { int left,right,dl,dr; };
    const auto row=[&](int index) {
        const auto raw=[index](int start,int step) {
            return std::bit_cast<int32_t>(uint32_t(start)+uint32_t(index)*uint32_t(step));
        };
        int left=raw(e.left,e.dl),right=raw(e.right,e.dr);
        bool low=(left>>16)<e.clip0,high=(right>>16)>e.clip1;
        return Row{low?e.clip0*one:left,high?e.clip1*one:right,low?0:e.dl,high?0:e.dr};
    };
    const int count=e.y1-e.y0;
    if (!e.dl && !e.dr) {
        const Row r=row(0);
        const int l=r.left>>16,after=(r.right>>16)+1;
        return l>=after || emit(e.poly,float(e.y0),float(e.y1),float(l),float(after),float(l),float(after));
    }
    for (int i=0;i<count;) {
        const int start=i++;
        const Row first=row(start);
        if ((first.left>>16)>(first.right>>16)) continue;
        int lo_l=first.left&0xffff,hi_l=lo_l,lo_r=first.right&0xffff,hi_r=lo_r;
        Row last=first;
        for (;i<count;++i) {
            const Row next=row(i);
            if ((next.left>>16)>(next.right>>16) || next.dl!=first.dl || next.dr!=first.dr ||
                int64_t(last.left)+first.dl!=next.left || int64_t(last.right)+first.dr!=next.right) break;
            const int fl=next.left&0xffff,fr=next.right&0xffff;
            const int new_lo_l=std::min(lo_l,fl),new_hi_l=std::max(hi_l,fl);
            const int new_lo_r=std::min(lo_r,fr),new_hi_r=std::max(hi_r,fr);
            if (new_hi_l-new_lo_l>max_fraction_range || new_hi_r-new_lo_r>max_fraction_range) break;
            lo_l=new_lo_l; hi_l=new_hi_l; lo_r=new_lo_r; hi_r=new_hi_r;
            last=next;
        }
        const float bias_l=(lo_l+hi_l)*(0.5f/one),bias_r=(lo_r+hi_r)*(0.5f/one);
        const float half_l=i-start>1 ? first.dl*(0.5f/one) : 0;
        const float half_r=i-start>1 ? first.dr*(0.5f/one) : 0;
        const float l0=first.left*(1.0f/one)-bias_l-half_l;
        const float r0=first.right*(1.0f/one)-bias_r+1-half_r;
        const float l1=last.left*(1.0f/one)-bias_l+half_l;
        const float r1=last.right*(1.0f/one)-bias_r+1+half_r;
        // Clipping a steep triangle at the viewport rounds its new Y on
        // the GPU's subpixel grid. Keep the original integer spans in that
        // case (Acropolis has a 163-pixel step at its right-hand edge).
        const bool inside=l0>=e.clip0 && l1>=e.clip0 && r0<=e.clip1+1 && r1<=e.clip1+1;
        if (l0<=r0 && l1<=r1 && inside) {
            if (!emit(e.poly,float(e.y0+start),float(e.y0+i),l0,r0,l1,r1)) return false;
        } else {
            // Integer rectangles also handle edges crossing inside a half-row.
            for (int k=start;k<i;++k) {
                const Row r=row(k);
                const float l=float(r.left>>16),after=float((r.right>>16)+1);
                if (!emit(e.poly,float(e.y0+k),float(e.y0+k+1),l,after,l,after)) return false;
            }
        }
    }
    return true;
}

// Edges and single-row spans have the same painter index. Preserve their
// cabinet order both for a standalone 3D image and for direct display.
template<class Emit>
bool vita_cabinet_mesh(std::span<const gpu3d_edge> edges,const gpu3d_span *spans,
                       size_t ns,size_t count,int width,int height,int max_fraction_range,Emit emit,
                       bool integer_rows=false)
{
    size_t spot=0,edge=0;
    while (spot<ns || edge<edges.size()) {
        if (edge<edges.size() && (spot==ns || edges[edge].poly<=spans[spot].poly)) {
            const auto &segment=edges[edge++];
            if (integer_rows) {
                if (!vita_integer_edge(segment,width,height,emit)) return false;
            } else if (!vita_fixed_edge(segment,width,height,max_fraction_range,emit)) return false;
        } else {
            const size_t begin=spot++;
            while (spot<ns && spans[spot].poly==spans[begin].poly) ++spot;
            if (!vita_span_mesh(spans+begin,spot-begin,count,width,height,emit)) return false;
        }
    }
    return true;
}
