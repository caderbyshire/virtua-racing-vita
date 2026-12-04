#pragma once
#include "src/gpu/gpu3d.h"
#include <algorithm>
#include <bit>
#include <cstdint>

// Join rows whose integer endpoints move by exactly the same amount each
// time. Half-row extrapolation places each boundary at the cabinet's integer
// X on the hardware pixel centre, including for one-pixel-wide strips.
template<class Emit>
bool vita_integer_edge(const gpu3d_edge &e,int width,int height,Emit &emit)
{
    if (e.y0<0 || e.y1>height || e.y1<=e.y0 || e.clip0<0 || e.clip1>=width) return false;
    if (e.clip0>e.clip1) return true;
    uint32_t left_fixed=e.left,right_fixed=e.right;
    auto left=[&] { return std::max(std::bit_cast<int32_t>(left_fixed)>>16,e.clip0); };
    auto right=[&] { return std::min(std::bit_cast<int32_t>(right_fixed)>>16,e.clip1)+1; };
    const auto advance=[&] { left_fixed+=uint32_t(e.dl); right_fixed+=uint32_t(e.dr); };
    if (!e.dl && !e.dr) {
        const int l=left(),r=right();
        return l>=r || emit(e.poly,e.y0,e.y1,l,r,l,r);
    }
    for (int y=e.y0;y<e.y1;) {
        const int first=y++,l=left(),r=right();
        advance();
        if (l>=r) continue;
        int last_l=l,last_r=r,dl=0,dr=0;
        if (y<e.y1) {
            const int next_l=left(),next_r=right();
            if (next_l<next_r) {
                dl=next_l-l; dr=next_r-r;
                last_l=next_l; last_r=next_r; ++y;
                advance();
                while (y<e.y1) {
                    const int a=left(),b=right();
                    if (a>=b || a-last_l!=dl || b-last_r!=dr) break;
                    last_l=a; last_r=b; ++y;
                    advance();
                }
            }
        }
        const int l0=2*l-dl,r0=2*r-dr,l1=2*last_l+dl,r1=2*last_r+dr;
        if (std::min(l0,l1)>=2*e.clip0 && std::max(r0,r1)<=2*(e.clip1+1) && l0<=r0 && l1<=r1) {
            if (!emit(e.poly,first,y,l0*.5f,r0*.5f,l1*.5f,r1*.5f)) return false;
        } else {
            // Keep tips and viewport intersections on integer pixel rows.
            int a=l,b=r;
            for (int row=first;row<y;++row,a+=dl,b+=dr)
                if (!emit(e.poly,row,row+1,a,b,a,b)) return false;
        }
    }
    return true;
}
