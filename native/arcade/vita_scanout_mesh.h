#pragma once
#include "src/gpu/gpu3d.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>

// The first physical pixel whose centre samples each original arcade coordinate.
struct VitaScanoutShape {
    int columns=0, rows=0, left=0, top=0;
    std::array<int,497> x{};
    std::array<int,385> y{};
    void cabinet() {
        if (columns==496 && rows==384) return;
        columns=496; rows=384; left=top=0;
        for (int i=0;i<=496;++i) x[i]=i;
        for (int i=0;i<=384;++i) y[i]=i;
    }
    void set(bool wide,bool fit) {
        const int w=wide ? 960 : 726, h=wide && !fit ? 540 : 544;
        if (w==columns && h==rows) return;
        columns=w; rows=h; left=(960-w)/2; top=(544-h)/2;
        auto align=[](int source,int dest,int size) {
            return (2*source*dest+size-1)/(2*size);
        };
        for (int i=0;i<=496;++i) x[i]=left+align(i,w,496);
        for (int i=0;i<=384;++i) y[i]=top+align(i,h,384);
    }
};

// One bit per original cabinet pixel. Visit the nearest paint first so a row
// can be omitted as soon as every pixel it would paint already has a colour.
struct VitaPanelCoverage {
    std::array<std::array<uint32_t,16>,384> covered;

    void clear() { for (auto &row : covered) row.fill(0); }

    bool visible(int y,int left,int right,bool checker) {
        auto &row=covered[y];
        const uint32_t ink=checker ? (y&1 ? 0xaaaaaaaau : 0x55555555u) : UINT32_MAX;
        const unsigned start=unsigned(left)/32,end=unsigned(right)/32;
        uint32_t first=(UINT32_MAX<<(left&31)) & ink;
        const uint32_t last=(UINT32_MAX>>(31-(right&31))) & ink;
        if (start==end) {
            const uint32_t mask=first & last,old=row[start];
            row[start]=old|mask;
            return (mask&~old)!=0;
        }
        uint32_t changed=first&~row[start];
        row[start]|=first;
        for (unsigned i=start+1;i<end;++i) { changed|=ink&~row[i]; row[i]|=ink; }
        changed|=last&~row[end];
        row[end]|=last;
        return changed!=0;
    }
};

// Keep the projected boundary within 5/16 pixel of every covered physical
// pixel boundary. This leaves ample margin at each half-pixel sampling centre.
struct VitaPanelSlope {
    float low,high;
    static constexpr float margin=0.3125f;
    static constexpr auto inverse=[] {
        std::array<float,545> result{};
        for (unsigned i=1;i<result.size();++i) result[i]=1.0f/float(i);
        return result;
    }();
    static VitaPanelSlope flat(int lines) {
        const float limit=lines>1 ? margin*inverse[lines-1] : 2048.0f;
        return {-limit,limit};
    }
    bool include(int delta,int near,int far) {
        low=std::max(low,(float(delta)-margin)*inverse[delta>0?near:far]);
        high=std::min(high,(float(delta)+margin)*inverse[delta<0?near:far]);
        return low<=high;
    }
    float middle() const { return (low+high)*0.5f; }
};

// Snap the cabinet's inclusive spans to the exact physical pixel boundaries.
// A checker row keeps its source parity even on displays that repeat that row.
template<class Emit>
bool vita_panel_polygons(const std::vector<gpu3d_poly> &polys,const std::vector<gpu3d_span> &spans,
                         const std::vector<gpu3d_edge> &edges,const VitaScanoutShape &shape,VitaPanelCoverage &coverage,Emit emit)
{
    coverage.clear();
    // At cabinet resolution the shader reads checker parity from both screen axes.
    const bool cabinet_grid=shape.columns==496 && shape.rows==384;
    struct Strip {
        uint32_t poly=0;
        int left=0,right=0,top=0,bottom=0;
        float lt=0,rt=0,lb=0,rb=0;
        VitaPanelSlope l_slope{},r_slope{};
        bool flat=true;
    } strip;
    const auto flush=[&] {
        return strip.top==strip.bottom || emit(strip.poly,strip.lt,strip.rt,strip.lb,strip.rb,
            shape.y[strip.top],shape.y[strip.bottom],strip.top);
    };
    const auto row=[&](uint32_t poly,int y,int l,int r) {
        if (l>r) return true;
        if (poly>=polys.size() || y<0 || y>=384 || l<0 || r>=496) return false;
        const unsigned flags=polys[poly].flags;
        if (flags&(G3_SHADOW|G3_ROWS)) return false;
        if (!coverage.visible(y,l,r,flags&G3_CHECKER)) return true;
        const int left=shape.x[l],right=shape.x[r+1];
        if (strip.bottom>strip.top && poly==strip.poly && y+1==strip.top && (cabinet_grid || !(flags&G3_CHECKER))) {
            if (strip.flat && left==strip.left && right==strip.right) {
                strip.top=y;
                return true;
            }
            const int bottom=shape.y[strip.bottom];
            const int near=bottom-shape.y[y+1],far=bottom-shape.y[y]-1;
            auto a=strip.flat ? VitaPanelSlope::flat(near) : strip.l_slope;
            auto b=strip.flat ? VitaPanelSlope::flat(near) : strip.r_slope;
            if (a.include(left-strip.left,near,far) && b.include(right-strip.right,near,far)) {
                const float dl=a.middle(),dr=b.middle();
                const float lt=strip.left+(far+0.5f)*dl,rt=strip.right+(far+0.5f)*dr;
                const float lb=strip.left-0.5f*dl,rb=strip.right-0.5f*dr;
                // GXM's clipping can round a steep new edge at the viewport boundary.
                if (lt>=shape.left && lb>=shape.left && rt<=shape.left+shape.columns &&
                    rb<=shape.left+shape.columns && lt<=rt && lb<=rb) {
                    strip.top=y; strip.lt=lt; strip.rt=rt; strip.lb=lb; strip.rb=rb;
                    strip.l_slope=a; strip.r_slope=b; strip.flat=false;
                    return true;
                }
            }
        }
        if (!flush()) return false;
        strip={poly,left,right,y,y+1,float(left),float(right),float(left),float(right)};
        return true;
    };
    // The GPU reads these front-to-back vertices through descending quad indices.
    size_t e=edges.size(),s=spans.size();
    while (e || s) {
        if (e && (!s || edges[e-1].poly>spans[s-1].poly)) {
            const auto &edge=edges[--e];
            if (edge.y0<0 || edge.y1>384 || edge.y0>edge.y1 || edge.clip0<0 || edge.clip1>=496) return false;
            const uint32_t rows=edge.y1-edge.y0;
            uint32_t a=uint32_t(edge.left)+rows*uint32_t(edge.dl);
            uint32_t b=uint32_t(edge.right)+rows*uint32_t(edge.dr);
            for (int y=edge.y1;y>edge.y0;) {
                --y; a-=uint32_t(edge.dl); b-=uint32_t(edge.dr);
                const int l=std::max(std::bit_cast<int32_t>(a)>>16,edge.clip0);
                const int r=std::min(std::bit_cast<int32_t>(b)>>16,edge.clip1);
                if (!row(edge.poly,y,l,r)) return false;
            }
        } else {
            const auto &span=spans[--s];
            if (!row(span.poly,span.y,span.xa,span.xb)) return false;
        }
    }
    return flush();
}
