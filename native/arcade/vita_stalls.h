#pragma once
#include "vita_reports.h"
#include <cstdint>

class VitaStalls {
    VitaReports &reports;
    const char *path;
    unsigned previous_phase=0, intervals=0, stalls=0;
    uint64_t longest=0;

    void summary() {
        if (!previous_phase || !intervals) return;
        VitaReportText text;
        text.print("summary phase=%02x intervals=%u stalls=%u longest_us=%llu\n",
                   previous_phase,intervals,stalls,(unsigned long long)(longest/1000));
        reports.submit(path,nullptr,text);
    }
public:
    VitaStalls(VitaReports &writer,bool benchmark,bool enabled,const char *version) : reports(writer),
        path(benchmark ? "ux0:data/virtua-racing/arcade-benchmark-stalls.txt" : "ux0:data/virtua-racing/arcade-stalls.txt") {
        if (!enabled) return;
        VitaReportText text;
        text.print("Build %s, gaps between picture submissions, threshold 100000 us\n",version);
        reports.submit(path,benchmark ? "ux0:data/virtua-racing/arcade-benchmark-stalls.tmp" : "ux0:data/virtua-racing/arcade-stalls.tmp",text);
    }
    void finish() { summary(); previous_phase=intervals=stalls=0; longest=0; }
    void picture(unsigned phase,int frame,uint64_t previous,uint64_t now,uint64_t board,unsigned steps,
                 uint64_t draw,uint64_t present) {
        if (!previous || previous_phase!=phase) {
            finish();
            previous_phase=phase;
            return;
        }
        if (!phase) return;
        ++intervals;
        uint64_t gap=now-previous;
        if (gap>=100000000) {
            ++stalls;
            if (stalls<=16 || gap>longest) {
                VitaReportText text;
                uint64_t measured=board+draw+present;
                text.print("stall phase=%02x frame=%d interval=%u gap_us=%llu board_us=%llu board_steps=%u draw_us=%llu present_us=%llu other_us=%llu\n",
                           phase,frame,intervals,(unsigned long long)(gap/1000),(unsigned long long)(board/1000),steps,
                           (unsigned long long)(draw/1000),(unsigned long long)(present/1000),
                           (unsigned long long)(gap>measured ? (gap-measured)/1000 : 0));
                reports.submit(path,nullptr,text);
            }
        }
        if (gap>longest) longest=gap;
        if (intervals%600==0) summary();
    }
};
