// Commit a cabinet picture into the framebuffer owned by screen.c.
struct Layer {
    Block memory;
    SceGxmTexture texture{};
    int w=0,h=0;
    uint64_t generation=0;
    const uint32_t *source=nullptr;
};
std::array<Layer,model1::TEX_COUNT> layers;
Block rects;
SceGxmRenderTarget *display_target=nullptr;
SceGxmFragmentProgram *layer_blend=nullptr;
SceGxmFragmentProgram *display_opaque=nullptr,*display_coverage=nullptr;
VitaScanoutShape shape;
std::vector<gpu3d_poly> frame_polys;
std::vector<gpu3d_span> frame_spans;
std::vector<gpu3d_edge> frame_edges;
VitaCabinetRaster plane;
int first_row=0,after_row=0;
uint64_t plane_gen=0;
std::vector<int> display_layers;
SceGxmTexture composed{};
struct Output { void *base=nullptr; SceGxmColorSurface surface{}; };
std::array<Output,2> outputs;
int prepared_target=-1;
bool present_ready=false, tried_present=false, display_pending=false;
SceGxmColorSurface *display_out=nullptr;
Vertex *display_blit=nullptr;
bool resolve_composition=false;
#ifdef VR_ENHANCED_GXM
#include "vita_enhanced_mesh.inc"
#endif
VitaScaleSample scale_sample;
bool previous_cpu_picture=false;
void upload_cabinet_picture(const uint32_t *picture,unsigned) {
    const size_t bytes=width*height*sizeof(*picture);
    const auto start=SDL_GetTicksNS();
    if (picture_dma_verified && ordered_dma_copy(background.data,picture,bytes)<0)
        picture_dma_verified=dma_upload=false;
    if (!picture_dma_verified) std::memcpy(background.data,picture,bytes);
    scale_sample.upload_ns=SDL_GetTicksNS()-start;
    scale_sample.used_dma=picture_dma_verified;
    scale_sample.trial_cpu_ns=uint64_t(upload_cpu_us)*1000;
    scale_sample.trial_dma_ns=uint64_t(upload_dma_us)*1000;
}
bool gpu_polygons=false,panel_polygons=false,panel_ready=false,original_grid=false,cabinet_polygons=false;
unsigned panel_quads=0;

bool wait_for_display() {
    if (!display_pending) return true;
    display_pending=false;
    return vr_screen_finish_work();
}

// The game can run the next board update while the display worker waits for
// the cabinet composition, resolves it, and scales it into the back buffer.
bool finish_display() {
    if (resolve_composition && (!wait_notification("composition fence") ||
        !resolve(0,height-1))) return false;
    const uint64_t start=SDL_GetTicksNS();
    if (!ok(sceGxmBeginScene(ctx,0,display_target,nullptr,nullptr,nullptr,display_out,nullptr),"display scene")) return false;
    const bool drawn=projection(960,544) && draw_rect(palette_tex,solid,display_blit) && draw_rect(composed,solid,display_blit+4);
    const bool finished=finish_scene(drawn);
    scale_sample.panel_ns=SDL_GetTicksNS()-start;
    return finished;
}
static constexpr unsigned rectangles=1024;

void release_present() {
#ifdef VR_ENHANCED_GXM
    for (auto &slot : enhanced_slots) slot.memory.release();
#endif
    for (auto &out : outputs) if (out.base) sceGxmUnmapMemory(out.base);
    for (auto &layer : layers) layer.memory.release();
    rects.release();
    if (display_target) sceGxmDestroyRenderTarget(display_target);
    if (layer_blend) sceGxmShaderPatcherReleaseFragmentProgram(patcher,layer_blend);
    if (display_coverage) sceGxmShaderPatcherReleaseFragmentProgram(patcher,display_coverage);
    if (display_opaque) sceGxmShaderPatcherReleaseFragmentProgram(patcher,display_opaque);
}
bool init_present() {
    if (tried_present) return present_ready;
    tried_present=true;
    SceGxmRenderTargetParams t{};
    t.width=960; t.height=544; t.scenesPerFrame=1;
    t.multisampleMode=SCE_GXM_MULTISAMPLE_NONE; t.driverMemBlock=-1;
    SceGxmBlendInfo blend{};
    blend.colorMask=SCE_GXM_COLOR_MASK_ALL;
    blend.colorFunc=blend.alphaFunc=SCE_GXM_BLEND_FUNC_ADD;
    blend.colorSrc=SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend.colorDst=SCE_GXM_BLEND_FACTOR_SRC_ALPHA;
    blend.alphaSrc=SCE_GXM_BLEND_FACTOR_ZERO;
    blend.alphaDst=SCE_GXM_BLEND_FACTOR_ONE;
    SceGxmBlendInfo coverage=blend;
    coverage.colorSrc=SCE_GXM_BLEND_FACTOR_SRC_ALPHA;
    coverage.colorDst=SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    SceGxmBlendInfo ink=blend;
    ink.colorSrc=SCE_GXM_BLEND_FACTOR_ONE;
    ink.colorDst=SCE_GXM_BLEND_FACTOR_ZERO;
    if (!ok(sceGxmCreateRenderTarget(&t,&display_target),"display target") ||
        !ok(sceGxmShaderPatcherCreateFragmentProgram(patcher,fragment_id,SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
            SCE_GXM_MULTISAMPLE_NONE,&ink,&vr_texture_v,&display_opaque),"opaque display layer") ||
        !ok(sceGxmShaderPatcherCreateFragmentProgram(patcher,fragment_id,SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
            SCE_GXM_MULTISAMPLE_NONE,&coverage,&vr_texture_v,&display_coverage),"display polygon coverage") ||
        !rects.allocate(rectangles*4*sizeof(Vertex),Memory::normal,true) ||
        !ok(sceGxmShaderPatcherCreateFragmentProgram(patcher,fragment_id,SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
            SCE_GXM_MULTISAMPLE_NONE,&blend,&vr_texture_v,&layer_blend),"layer blend") ||
        !ok(sceGxmTextureInitLinear(&composed,background.data,SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1RGB,width,height,0),"composed picture")) return false;
    sceGxmTextureSetUAddrMode(&composed,SCE_GXM_TEXTURE_ADDR_CLAMP);
    sceGxmTextureSetVAddrMode(&composed,SCE_GXM_TEXTURE_ADDR_CLAMP);
    sceGxmTextureSetMinFilter(&composed,SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&composed,SCE_GXM_TEXTURE_FILTER_POINT);
    return present_ready=true;
}
SceGxmColorSurface *output_surface() {
    void *base=vr_screen_native_back();
    if (!base) return nullptr;
    for (auto &out : outputs) {
        if (out.base==base) return &out.surface;
        if (out.base) continue;
        constexpr unsigned bytes=(960*544*4+0x3ffff)&~0x3ffffu;
        if (!ok(sceGxmMapMemory(base,bytes,SCE_GXM_MEMORY_ATTRIB_RW),"screen memory")) return nullptr;
        if (!ok(sceGxmColorSurfaceInit(&out.surface,SCE_GXM_COLOR_FORMAT_A8B8G8R8,SCE_GXM_COLOR_SURFACE_LINEAR,
                    SCE_GXM_COLOR_SURFACE_SCALE_NONE,SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,960,544,960,base),"screen surface")) {
            sceGxmUnmapMemory(base);
            return nullptr;
        }
        out.base=base;
        return &out.surface;
    }
    return nullptr;
}

bool upload(Layer &l,const model1::gpu_image &im) {
    if (!im.px || im.w<=0 || im.h<=0 || im.w>4096 || im.h>4096 || im.stride<size_t(im.w)) return false;
    const unsigned stride=(unsigned(im.w)+7u)&~7u;
    if (l.w!=im.w || l.h!=im.h) {
        l.memory.release();
        l.w=l.h=0; l.source=nullptr;
        if (!l.memory.allocate(stride*im.h*4,Memory::normal,true) ||
            !ok(sceGxmTextureInitLinear(&l.texture,l.memory.data,SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ARGB,im.w,im.h,0),"layer texture")) return false;
        sceGxmTextureSetUAddrMode(&l.texture,SCE_GXM_TEXTURE_ADDR_CLAMP);
        sceGxmTextureSetVAddrMode(&l.texture,SCE_GXM_TEXTURE_ADDR_CLAMP);
        sceGxmTextureSetMinFilter(&l.texture,SCE_GXM_TEXTURE_FILTER_POINT);
        sceGxmTextureSetMagFilter(&l.texture,SCE_GXM_TEXTURE_FILTER_POINT);
        l.w=im.w; l.h=im.h;
    }
    if (l.source==im.px && im.gen && l.generation==im.gen) return true;
    auto *dst=static_cast<uint32_t *>(l.memory.data);
    if (l.source==im.px && im.previous_gen && l.generation==im.previous_gen &&
        im.h==int(height) && im.stride==stride) {
        for (uint64_t bands=im.changed_bands & ((uint64_t{1}<<(height/8))-1);bands;) {
            const unsigned first=std::countr_zero(bands);
            const unsigned count=std::countr_one(bands>>first);
            const size_t offset=size_t(first)*8*stride;
            upload_pixels(dst+offset,im.px+offset,size_t(count)*8*stride*4);
            bands &= ~(((uint64_t{1}<<count)-1)<<first);
        }
    } else if (im.stride==stride) upload_pixels(dst,im.px,size_t(stride)*im.h*4);
    else for (int y=0;y<im.h;++y) memcpy(dst+size_t(y)*stride,im.px+size_t(y)*im.stride,size_t(im.w)*4);
    l.source=im.px; l.generation=im.gen;
    return true;
}

static void rectangle(Vertex *v,float x0,float y0,float x1,float y1,float u0,float v0,float u1,float v1) {
    v[0]={x0,y0,u0,v0}; v[1]={x1,y0,u1,v0}; v[2]={x0,y1,u0,v1}; v[3]={x1,y1,u1,v1};
}

void screen_rectangles(Vertex *blit,int black,bool wide,bool fit) {
    const int cols=wide?960:726,rows=wide && !fit?540:544;
    const int left=(960-cols)/2,top=(544-rows)/2;
    const float ink=(black+0.5f)/atlas_height;
    rectangle(blit,0,0,960,544,0.0625f,ink,0.0625f,ink);
    // Cabinet pixel centres exactly on a texel boundary round up. The
    // bias is smaller than the nearest distinct sample in all three shapes.
    constexpr float du=1.0f/(2048*width),dv=1.0f/(2048*height);
    rectangle(blit+4,float(left),float(top),float(left+cols),float(top+rows),du,dv,1+du,1+dv);
}
bool display_job(bool polygons) {
#ifdef VR_ENHANCED_GXM
    if (vr_bench_wait_timing) {
        cost=&vita_gxm_costs[job_serial%vita_gxm_costs.size()];
        *cost={job_serial,0,0};
    }
#endif
    bool result=polygons ? finish_cabinet_frame() : finish_display();
#ifdef VR_ENHANCED_GXM
    cost=nullptr;
#endif
    return result;
}
bool queue_display(Vertex *blit, SceGxmColorSurface *out, int black, bool wide, bool fit, bool fps, bool resolve_first) {
    screen_rectangles(blit,black,wide,fit);
    resolve_composition=resolve_first;
    display_out=out;
    display_blit=blit;
#ifdef VR_ENHANCED_GXM
    job_serial=vr_screen_last_latch().serial+1;
#endif
    display_pending=vr_screen_queue_native([](void *context) {
        return static_cast<VitaGPU *>(context)->display_job(false);
    },this,fps);
    return display_pending;
}

// The display shader samples the original checker row using cabinet X.
// Geometry is snapped to the first physical pixel that samples each cabinet
// coordinate, including the two cropped black bars. Nothing is read back.
VitaPanelCoverage panel_coverage;
bool prepare_panel_polygons() {
    VertexWriter writer(*this);
    unsigned previous=UINT32_MAX;
    float ink=0;
    bool checker_row=false;
    panel_quads=0;
    const float cabinet_per_pixel=float(width)/shape.columns;
    const auto emit=[&](unsigned id,float lt,float rt,float lb,float rb,int y0,int y1,int row) {
        if (panel_quads==quad_limit || id>=frame_polys.size()) return false;
        if (id!=previous) {
            const auto &poly=frame_polys[id];
            if (poly.flags&(G3_SHADOW|G3_ROWS)) return false;
            checker_row=(poly.flags&G3_CHECKER)!=0;
            const int slot=ink_row(poly.colour|0xff000000u,checker_row);
            if (slot<0) return false;
            ink=(float(slot)+0.5f)/atlas_height;
            previous=id;
        }
        const float phase=(row&1)+1.0f/2048;
        const auto at=[&](float x,int y)->Vertex {
            float u=0.5f/atlas_width;
            if (checker_row) u=original_grid ? (x+y-0.5f)/atlas_width
                                             : ((x-shape.left)*cabinet_per_pixel+phase)/atlas_width;
            return {x,float(y),u,ink};
        };
        auto *v=writer.next_quad();
        v[0]=at(lt,y0); v[1]=at(rt,y0); v[2]=at(lb,y1); v[3]=at(rb,y1);
        ++panel_quads;
        return true;
    };
    if (original_grid) {
        // At 496 by 384 the original cabinet edges already describe the
        // output grid. Let GXM paint overlaps in their original order.
        const auto cabinet=[&](unsigned id,float y0,float y1,float l0,float r0,float l1,float r1) {
            return emit(id,l0,r0,l1,r1,int(y0),int(y1),int(y0));
        };
        if (!vita_cabinet_mesh(frame_edges,frame_spans.data(),frame_spans.size(),
                               frame_polys.size(),width,height,edge_fraction_range,cabinet,integer_edge_rows)) return false;
    } else if (!vita_panel_polygons(frame_polys,frame_spans,frame_edges,shape,panel_coverage,emit)) {
        return false;
    }
    writer.flush();
    return true;
}

bool draw_panel_polygons() {
#ifdef VR_ENHANCED_GXM
    const auto start=cost ? SDL_GetTicksNS() : 0;
#endif
    sceGxmSetFragmentProgram(ctx,display_coverage);
    if (!ok(sceGxmSetFragmentTexture(ctx,0,&palette_tex),"display polygon ink")) return false;
    // Panel coverage emits front-to-back. Cabinet edges arrive back-to-front.
    for (unsigned done=0;done<panel_quads;) {
        const unsigned count=std::min(index_quads,panel_quads-done);
        const unsigned first=original_grid ? done : panel_quads-done-count;
        const auto *v=static_cast<Vertex *>(vertices.data)+(first+1)*4;
        const auto *ix=static_cast<uint16_t *>(indices.data);
#ifdef VR_ENHANCED_GXM
        if (enhanced_target) {
            v=enhanced_slots[enhanced_slot].verts()+first*4;
            ix=enhanced_slots[enhanced_slot].indices();
        }
#endif
        if (!original_grid) ix+=(2*index_quads-count)*6;
        done+=count;
        if (!ok(sceGxmSetVertexStream(ctx,0,v),"display polygon vertices") ||
            !ok(sceGxmDraw(ctx,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U16,ix,count*6),"display polygons")) return false;
        ++direct_draw_calls;
    }
#ifdef VR_ENHANCED_GXM
    if (start) cost->submit_ns+=SDL_GetTicksNS()-start;
#endif
    ++panel_frames;
    panel_rectangles+=panel_quads;
    return true;
}

bool finish_cabinet_frame() {
    constexpr int polygons=model1::TEX_3D;
    // All geometry belongs to this job until take_target waits for it. Build
    // the vertices alongside the next board update, before opening a GXM scene.
    if (panel_polygons && !panel_ready && !prepare_panel_polygons()) {
        panel_polygons=false;
        ++panel_fallbacks;
    }
    if (!panel_polygons && std::find(display_layers.begin(),display_layers.end(),polygons)!=display_layers.end() && prepared_target>=0) {
        ++plane_gen;
        if (!plane.render(frame_polys,frame_spans,frame_edges,first_row,after_row) ||
            !upload(layers[polygons],{plane.data(),int(width),int(height),width,plane_gen,plane_gen-1,plane.changed_bands()})) return false;
    }
    auto *scene=original_grid ? target : display_target;
    auto *output=original_grid ? &surface : display_out;
    auto begin_scene=[&](SceGxmRenderTarget *target_surface,SceGxmColorSurface *colour,const char *name) {
#ifdef VR_GXM_STAGE_TRACE
        const uint64_t start=cost ? SDL_GetTicksNS() : 0;
#endif
        auto err=sceGxmBeginScene(ctx,0,target_surface,nullptr,nullptr,nullptr,colour,nullptr);
#ifdef VR_GXM_STAGE_TRACE
        if (start) cost->scene_begin+=SDL_GetTicksNS()-start;
#endif
        return ok(err,name);
    };
    if (!begin_scene(scene,output,"race scene")) return false;
    Vertex *v=static_cast<Vertex *>(rects.data);
    bool drawn=projection(original_grid?width:960,original_grid?height:544) && draw_rect(palette_tex,solid,v);
    for (int texture : display_layers) {
        if (!drawn) break;
        v+=4;
        if (texture<0) drawn=draw_rect(palette_tex,solid,v);
        else if (texture==polygons && panel_polygons) drawn=draw_panel_polygons();
        else {
            drawn=draw_rect(layers[texture].texture,texture==model1::TEX_SKY ? display_opaque : layer_blend,v);
            if (texture==polygons && prepared_target>=0) ++direct_draw_calls;
        }
    }
    if (!finish_scene(drawn)) return false;
#ifdef VR_GXM_STAGE_TRACE
    if (cost) cost->cabinet_fence=cost->fence_ns;
#endif
    if (!original_grid) return true;
    // Publish the completed tile surface before sampling it in a second scene.
    if (!resolve(0,height-1)) return false;
#ifdef VR_GXM_STAGE_TRACE
    if (cost) cost->resolve_fence=cost->fence_ns-cost->cabinet_fence;
#endif
    if (!begin_scene(display_target,display_out,"cabinet scanout")) return false;
    bool finished=finish_scene(projection(960,544) && draw_rect(palette_tex,solid,display_blit) &&
                        draw_rect(composed,solid,display_blit+4));
#ifdef VR_GXM_STAGE_TRACE
    if (cost) cost->panel_fence=cost->fence_ns-cost->cabinet_fence-cost->resolve_fence;
#endif
    return finished;
}
public:
void set_gpu_polygons(bool enabled,bool cabinet_grid) override {
    gpu_polygons=enabled;
    cabinet_polygons=cabinet_grid;
}
bool make_targets(int w,int h,int) override { return w==int(width) && h==int(height) && init_present(); }
bool acquire_polygon_target(int w,int h,int top,int bottom) {
    if (w!=int(width) || h!=int(height) || top<0 || bottom>=int(height) || top>bottom) return false;
#ifdef VR_GXM_STAGE_TRACE
    VitaStageTimer wait(vita_cpu_stages.target_wait,vita_stage_active);
#endif
    return wait_for_display();
}
#ifdef VR_GXM_FUSED_MESH
bool take_sorted_target(size_t count,const VitaBatchAt &batch_at,int w,int h,int top,int bottom,
                        bool blend_shadows,int target_id) override {
    if (!gpu_polygons || !cabinet_polygons || !acquire_polygon_target(w,h,top,bottom)) return false;
    const uint64_t start=SDL_GetTicksNS();
    enhanced_target=pack_sorted_mesh(count,batch_at,blend_shadows);
    enhanced_vertices_ns+=SDL_GetTicksNS()-start;
    if (!enhanced_target) return false;
    frame_polys.clear(); frame_spans.clear(); frame_edges.clear();
    first_row=top; after_row=bottom+1; prepared_target=target_id;
    return true;
}
#endif
bool take_target(std::vector<gpu3d_poly> &polys,std::vector<gpu3d_span> &spans,size_t extra,
                 int w,int h,int top,int bottom,int target_id) override {
    if (extra || !acquire_polygon_target(w,h,top,bottom)) return false;
    if (std::any_of(polys.begin(),polys.end(),[](const auto &p){ return p.flags&(G3_SHADOW|G3_ROWS); })) return false;
#ifdef VR_ENHANCED_GXM
    enhanced_target=vr_enhanced_recording;
    if (enhanced_target) {
        const uint64_t start=SDL_GetTicksNS();
        bool built=build_enhanced_mesh(polys);
        enhanced_vertices_ns+=SDL_GetTicksNS()-start;
        if (!built) { enhanced_target=false; return false; }
    }
#endif
    frame_polys.swap(polys); frame_spans.swap(spans); frame_edges.swap(edges);
    first_row=top; after_row=bottom+1; prepared_target=target_id;
    return true;
}
// The CPU renderer already produced the entire cabinet image. Upload it once
// and let the display worker scale it while the main thread runs the next update.
bool present_cpu_picture(const uint32_t *picture,bool wide,bool fit,bool fps,VitaScaleSample *previous=nullptr,unsigned phase=0) override {
    if (!wait_for_display() || !init_present()) return false;
    // The worker has completed the preceding panel scene and published its timing.
    if (previous && previous_cpu_picture) *previous=scale_sample;
    previous_cpu_picture=false;
    auto *out=output_surface();
    const int black=ink_row(0xff000000,false);
    if (!out || black<0) return false;
    upload_cabinet_picture(picture,phase);
    previous_cpu_picture=queue_display(static_cast<Vertex *>(rects.data),out,black,wide,fit,fps,false);
    return previous_cpu_picture;
}
bool present_gpu_polygons(const model1::gpu_parts &parts,bool wide,bool fit,bool fps) {
    if (!wait_for_display() || !init_present() || parts.ops.size()+2>rectangles || (parts.d3_target>=0 && prepared_target!=parts.d3_target))
        return false;
    auto *v=static_cast<Vertex *>(rects.data);
    const int black=ink_row(0xff000000,false);
    if (black<0) return false;
    std::array<bool,model1::TEX_COUNT> uploaded{};
    for (size_t i=0;i<parts.ops.size();++i) {
        const auto &op=parts.ops[i];
        if (op.tex<0) {
            int ink=ink_row(op.colour,false);
            if (ink<0) return false;
            float row=(ink+0.5f)/atlas_height;
            rectangle(v+4*i,op.dx,op.dy,op.dx+op.dw,op.dy+op.dh,0.0625f,row,0.0625f,row);
            continue;
        }
        if (op.tex>=model1::TEX_COUNT) return false;
        if (op.tex==model1::TEX_3D && parts.d3_target>=0) continue;
        const auto &im=parts.img[op.tex];
        if (!im.px || op.dw<=0 || op.dh<=0) continue;
        if (!uploaded[op.tex] && !upload(layers[op.tex],im)) return false;
        uploaded[op.tex]=true;
        const float x0=std::clamp(float(op.clip_x0),op.dx,op.dx+op.dw);
        const float x1=std::clamp(float(op.clip_x1),op.dx,op.dx+op.dw);
        rectangle(v+4*i,x0,op.dy,x1,op.dy+op.dh,(op.sx+(x0-op.dx)*op.sw/op.dw)/im.w,
            op.sy/im.h,(op.sx+(x1-op.dx)*op.sw/op.dw)/im.w,(op.sy+op.sh)/im.h);
    }
    auto *out=output_surface();
    if (!out || !ok(sceGxmBeginScene(ctx,0,target,nullptr,nullptr,nullptr,&surface,nullptr),"compose scene")) return false;
    bool drawn=projection(width,height);
    for (size_t i=0;drawn && i<parts.ops.size();++i) {
        const auto &op=parts.ops[i];
        if (op.tex<0) drawn=draw_rect(palette_tex,solid,v+4*i);
        else if (op.tex==model1::TEX_3D && parts.d3_target>=0) drawn=draw_batches(true);
        else if (uploaded[op.tex] && op.dw>0 && op.dh>0) drawn=draw_rect(layers[op.tex].texture,op.tex==model1::TEX_SKY?solid:layer_blend,v+4*i);
    }
    if (!drawn) return finish_scene(false);
    ++complete.value;
    if (!ok(sceGxmEndScene(ctx,nullptr,&complete),"end composition")) return false;

    return queue_display(v+parts.ops.size()*4,out,black,wide,fit,fps,true);
}
bool present(const model1::gpu_parts &parts,bool wide,bool fit,bool fps) override {
    previous_cpu_picture=false;
    if (!wait_for_display() || !init_present() || parts.ops.size()+2>rectangles || (parts.d3_target>=0 && prepared_target!=parts.d3_target))
        return false;
    prepared_target=parts.d3_target;
    panel_polygons=gpu_polygons && prepared_target>=0;
    original_grid=panel_polygons && cabinet_polygons;
    if (original_grid) shape.cabinet();
    else shape.set(wide,fit);
    bool mesh_ready=false;
#ifdef VR_ENHANCED_GXM
    mesh_ready=original_grid && enhanced_target;
    if (mesh_ready) panel_quads=enhanced_slots[enhanced_slot].quads;
#endif
    if (!mesh_ready && occupied>atlas_height*3/4) { atlas_keys.fill(UINT64_MAX); occupied=0; }
    panel_ready=mesh_ready;
    size_t maximum_strips=frame_spans.size();
    if (panel_polygons && !original_grid) {
        for (const auto &edge:frame_edges) maximum_strips+=unsigned(edge.y1-edge.y0);
        if (maximum_strips>quad_limit) panel_ready=prepare_panel_polygons();
    }
    if (panel_polygons && !original_grid && maximum_strips>quad_limit && !panel_ready) {
        // Extremely dense lists can exceed one panel mesh. The cabinet-size
        // hardware path still draws them with its original fixed-point edges.
        ++panel_fallbacks;
        frame_edges.swap(edges);
        const bool ready=prepare(frame_polys.data(),frame_polys.size(),frame_spans.data(),frame_spans.size());
        frame_edges.swap(edges);
        panel_polygons=false;
        return ready && present_gpu_polygons(parts,wide,fit,fps);
    }
    display_layers.clear();
    auto *v=static_cast<Vertex *>(rects.data);
    const int black=ink_row(0xff000000,false);
    if (black<0) return false;
    const float bar=(black+0.5f)/atlas_height;
    rectangle(v,0,0,original_grid?width:960,original_grid?height:544,0.0625f,bar,0.0625f,bar);
    std::array<bool,model1::TEX_COUNT> uploaded{};
    constexpr float bias=1.0f/2048;
    for (size_t i=0;i<parts.ops.size();++i) {
        const auto &op=parts.ops[i];
        if (op.dw<=0 || op.dh<=0) continue;
        const int l=std::clamp(int(std::max(op.dx,float(op.clip_x0))),0,int(width));
        const int r=std::clamp(int(std::min(op.dx+op.dw,float(op.clip_x1))),0,int(width));
        const int t=std::clamp(int(op.dy),0,int(height)),b=std::clamp(int(op.dy+op.dh),0,int(height));
        const float x0=shape.x[l],x1=shape.x[r],y0=shape.y[t],y1=shape.y[b];
        if (op.tex<0) {
            const int slot=ink_row(op.colour|0xff000000u,false);
            if (slot<0) return false;
            const float ink=(slot+0.5f)/atlas_height;
            display_layers.push_back(-1);
            rectangle(v+4*display_layers.size(),x0,y0,x1,y1,0.0625f,ink,0.0625f,ink);
            continue;
        }
        if (op.tex>=model1::TEX_COUNT) return false;
        const auto &im=parts.img[op.tex];
        if (!im.px) continue;
        if (op.tex!=model1::TEX_3D || parts.d3_target<0) {
            if (!uploaded[op.tex] && !upload(layers[op.tex],im)) return false;
            uploaded[op.tex]=true;
        }
        display_layers.push_back(op.tex);
        const auto u=[&](float x){return (op.sx+((x-shape.left)*(float(width)/shape.columns)-op.dx+bias)*op.sw/op.dw)/im.w;};
        const auto w=[&](float y){return (op.sy+((y-shape.top)*(float(height)/shape.rows)-op.dy+bias)*op.sh/op.dh)/im.h;};
        rectangle(v+4*display_layers.size(),x0,y0,x1,y1,u(x0),w(y0),u(x1),w(y1));
    }
    if (original_grid) {
        if (display_layers.size()+3>rectangles) return false;
        display_blit=v+(display_layers.size()+1)*4;
        screen_rectangles(display_blit,black,wide,fit);
    }
    display_out=output_surface();
    if (!display_out) return false;
#ifdef VR_ENHANCED_GXM
    job_serial=vr_screen_last_latch().serial+1;
#endif
    display_pending=vr_screen_queue_native([](void *context) {
        return static_cast<VitaGPU *>(context)->display_job(true);
    },this,fps);
    return display_pending;
}
private:
