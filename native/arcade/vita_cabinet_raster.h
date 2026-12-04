#pragma once
#include "src/gpu/gpu3d.h"
#include <algorithm>
#include <bit>
#include <cstdint>
#include "vita_raster_rows.h"

// Paint the original inclusive 16.16 spans into a transparent cabinet-size plane.
// Checker holes retain the previous polygon or the tile layer underneath.
class VitaCabinetRaster {
    static constexpr int width=496, height=384;
    static constexpr uint32_t transparent=0xff000000;
    std::vector<uint32_t> pixels=std::vector<uint32_t>(width*height,transparent);
    int previous_top=height,previous_bottom=0;

    uint64_t bands=0;

public:
    uint64_t changed_bands() const { return bands; }
    const uint32_t *data() const { return pixels.data(); }
    bool render(const std::vector<gpu3d_poly> &polys,const std::vector<gpu3d_span> &spans,
                const std::vector<gpu3d_edge> &edges,int top,int bottom) {
        if (top<0 || bottom>height || top>bottom) return false;
        std::fill(pixels.begin()+previous_top*width,
                  pixels.begin()+std::max(previous_top,previous_bottom)*width,transparent);
        const int first=std::min(top,previous_top)/8;
        const int after=(std::max(bottom,previous_bottom)+7)/8;
        bands=((uint64_t{1}<<after)-1) & ~((uint64_t{1}<<first)-1);
        previous_top=top; previous_bottom=bottom;
        size_t e=0,s=0;
        while (e<edges.size() || s<spans.size()) {
            if (e<edges.size() && (s==spans.size() || edges[e].poly<=spans[s].poly)) {
                const auto &edge=edges[e++];
                if (edge.poly>=polys.size() || edge.y0<top || edge.y1>bottom || edge.y0>edge.y1 ||
                    edge.clip0<0 || edge.clip1>=width) return false;
                const auto &poly=polys[edge.poly];
                const VitaRasterInk ink(poly.colour&0xffffff);
                auto *row=pixels.data()+edge.y0*width;
                if (poly.flags&G3_CHECKER)
                    ink.slope<true>(row,width,edge.y0,edge.y1,edge.left,edge.right,edge.dl,edge.dr,edge.clip0,edge.clip1);
                else
                    ink.slope<false>(row,width,edge.y0,edge.y1,edge.left,edge.right,edge.dl,edge.dr,edge.clip0,edge.clip1);
            } else {
                const auto &line=spans[s++];
                if (line.xa>line.xb) continue;
                if (line.poly>=polys.size() || line.y<top || line.y>=bottom ||
                    line.xa<0 || line.xb>=width) return false;
                const auto &poly=polys[line.poly];
                const VitaRasterInk ink(poly.colour&0xffffff);
                auto *row=pixels.data()+line.y*width;
                if (poly.flags&G3_CHECKER) ink.span<true>(row,line.y,line.xa,line.xb);
                else ink.span<false>(row,line.y,line.xa,line.xb);
            }
        }
        return true;
    }
};
