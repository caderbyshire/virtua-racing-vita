#pragma once
#include "vita_enhanced_cost.h"
#ifndef VR_ENHANCED_RUN_ID
#define VR_ENHANCED_RUN_ID "0095"
#endif
#include <psp2/display.h>
#include <cstdio>
#include <vector>
extern "C" {
#include "../screen.h"
extern uint64_t vr_bench_display_wait_ns;
extern bool vr_bench_wait_timing;
}

// Submit identifies the next picture. Its latch is collected on the following
// acquire. Contiguous grid-to-driving intervals belong to their arriving picture.
class VitaEnhancedTrace {
    struct Row {
        unsigned phase{},tick{},updates{},direct{},gap{};
        uint64_t board{},sound{},model{},vertices{},draw{},wait{},submit{},fence{};
#ifdef VR_GXM_STAGE_TRACE
        VitaCpuStages cpu{};
        VitaGxmCost gpu{};
#endif
    };
    std::vector<Row> rows;
    Row pending{};
    uint32_t expected{}, previous_refresh{};
    unsigned last_phase{};
    bool trial, valid=true;
    float hz=0;
    void collect() {
        if (!pending.phase) return;
        const auto latch=vr_screen_last_latch();
        if (latch.serial!=expected) { valid=false; pending={}; last_phase=0; return; }
        if (last_phase) {
            const auto &cost=vita_gxm_costs[latch.serial%vita_gxm_costs.size()];
            if (cost.serial==latch.serial) {
                pending.submit=cost.submit_ns;
                pending.fence=cost.fence_ns;
#ifdef VR_GXM_STAGE_TRACE
                pending.gpu=cost;
#endif
            }
            if (pending.direct && !pending.submit) valid=false;
            pending.gap=latch.refresh-previous_refresh;
            if (!pending.gap || rows.size()==rows.capacity()) valid=false;
            else rows.push_back(pending);
        }
        previous_refresh=latch.refresh;
        last_phase=pending.phase;
        pending={};
    }
public:
    static constexpr char next_pass[]="ux0:data/virtua-racing/enhanced-" VR_ENHANCED_RUN_ID "-next";
    static bool exists(const char *path) {
        FILE *f=fopen(path,"rb");
        if (f) fclose(f);
        return f!=nullptr;
    }
    static bool picture(unsigned phase,const char *kind,const uint32_t *p,unsigned w,unsigned h,unsigned pitch) {
        char path[128];
        snprintf(path,sizeof(path),"ux0:data/virtua-racing/gxm-" VR_ENHANCED_RUN_ID "-%02x-%s.bin",phase,kind);
        FILE *out=fopen(path,"wb");
        if (!out) return false;
        bool ok=true;
        for (unsigned y=0;y<h && ok;++y) ok=fwrite(p+y*pitch,4,w,out)==w;
        return fclose(out)==0 && ok;
    }
    uint64_t sound_ns=0;
    VitaEnhancedTrace(bool active,bool gpu) : trial(gpu) {
        if (active) {
            rows.reserve(32768);
            valid=sceDisplayGetRefreshRate(&hz)>=0 && hz>0;
            vr_bench_wait_timing=true;
        }
    }
    void submit(unsigned phase,unsigned tick,unsigned updates,uint64_t board,uint64_t model,
                uint64_t vertices,uint64_t draw,bool direct) {
        collect();
        if (phase==0x12 || phase==0x14) {
            pending={phase,tick,updates,unsigned(direct),0,board,sound_ns,model,vertices,draw,vr_bench_display_wait_ns};
#ifdef VR_GXM_STAGE_TRACE
            pending.cpu=vita_cpu_stages;
#endif
            expected=vr_screen_last_latch().serial+1;
        } else last_phase=0;
        sound_ns=vr_bench_display_wait_ns=0;
    }
    bool finish(unsigned pair_id,unsigned finish_time) {
        collect();
        vr_bench_wait_timing=false;
#ifdef VR_GXM_STAGE_TRACE
        const char *path="ux0:data/virtua-racing/gxm-" VR_ENHANCED_RUN_ID "-stages.csv";
        const char *tmp="ux0:data/virtua-racing/gxm-" VR_ENHANCED_RUN_ID "-stages.tmp";
#else
        const char *path=trial ? "ux0:data/virtua-racing/gxm-" VR_ENHANCED_RUN_ID "-trial.csv" : "ux0:data/virtua-racing/gxm-" VR_ENHANCED_RUN_ID "-control.csv";
        const char *tmp=trial ? "ux0:data/virtua-racing/gxm-" VR_ENHANCED_RUN_ID "-trial.tmp" : "ux0:data/virtua-racing/gxm-" VR_ENHANCED_RUN_ID "-control.tmp";
#endif
        if (!valid || rows.empty()) return false;
        FILE *out=fopen(tmp,"wb");
        if (!out) return false;
        fputs("phase,tick,updates,direct,panel_hz,gap_refreshes,board_ns,sound_join_ns,model_prep_ns,vertex_pack_ns,draw_ns,display_wait_ns,gxm_submit_ns,gpu_fence_ns,pair_id,finish_time",out);
#ifdef VR_GXM_STAGE_TRACE
        fputs(",record_ns,sort_ns,tile_decode_ns,hud_main_ns,hud_worker_ns,layer_join_ns,target_wait_ns,scene_begin_ns,cabinet_fence_ns,resolve_fence_ns,panel_fence_ns",out);
#endif
        fputc('\n',out);
        unsigned grid=0,drive=0,gpu_grid=0,gpu_drive=0;
        for (const Row &r:rows) {
            (r.phase==0x12 ? grid : drive)++;
            (r.phase==0x12 ? gpu_grid : gpu_drive)+=r.direct;
            fprintf(out,"%u,%u,%u,%u,%.3f,%u,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%u,%u",r.phase,r.tick,r.updates,r.direct,hz,r.gap,
                (unsigned long long)r.board,(unsigned long long)r.sound,(unsigned long long)r.model,
                (unsigned long long)r.vertices,(unsigned long long)r.draw,(unsigned long long)r.wait,(unsigned long long)r.submit,(unsigned long long)r.fence,pair_id,finish_time);
#ifdef VR_GXM_STAGE_TRACE
            for (uint64_t ns : {r.cpu.record,r.cpu.sort,r.cpu.tiles,r.cpu.hud_main,r.cpu.hud_worker,
                                r.cpu.layer_join,r.cpu.target_wait,r.gpu.scene_begin,r.gpu.cabinet_fence,
                                r.gpu.resolve_fence,r.gpu.panel_fence})
                fprintf(out,",%llu",(unsigned long long)ns);
#endif
            fputc('\n',out);
        }
        bool ok=!ferror(out);
        return fclose(out)==0 && ok && grid && drive>600 && (!trial || (gpu_grid && gpu_drive)) && rename(tmp,path)==0;
    }
};
