#pragma once
#include "src/gpu/gpu3d.h"
#include "src/machine/model1.h"

#include <functional>
#include <span>

struct VitaSortedBatch {
    int x1,x2,y1,y2;
    std::span<model1::quad_t *const> faces;
};
using VitaBatchAt = std::function<VitaSortedBatch(size_t)>;

// Renders cabinet polygons and layers with GXM into display buffers owned by screen.c.
struct VitaScaleSample {
    uint64_t upload_ns=0,panel_ns=0;
    uint64_t trial_cpu_ns=0,trial_dma_ns=0;
    bool used_dma=false;
};

class VitaRenderer : public gpu3d {
public:
    bool dma_upload=false;
    bool integer_edge_rows=false;
    uint64_t enhanced_vertices_ns=0, enhanced_draws=0;
    uint64_t upload_cpu_us=0,upload_dma_us=0;
    uint64_t direct_draw_calls=0,panel_frames=0,panel_rectangles=0,panel_fallbacks=0;
    virtual bool take_sorted_target(size_t count,const VitaBatchAt &batch_at,int w,int h,int top,int bottom,
                                    bool blend_shadows,int target) { return false; }
    virtual void set_gpu_polygons(bool enabled,bool cabinet_grid) {}
    virtual bool present_cpu_picture(const uint32_t *,bool,bool,bool,VitaScaleSample *previous=nullptr,unsigned phase=0) { return false; }
    virtual bool present(const model1::gpu_parts &,bool,bool,bool) { return false; }
};

std::unique_ptr<VitaRenderer> make_vita_gpu();

#ifdef VR_VITA_GXM_PRESENT
bool check_vita_scanout(VitaRenderer &gpu);
#endif
