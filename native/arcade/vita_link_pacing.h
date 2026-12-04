#pragma once
#include "vita_reports.h"
#include <psp2/display.h>
extern "C" {
#include "../screen.h"
}

// Count latched racing pictures over short windows for the whole linked drive.
// The acquire in the display path observes the previous submission.
class VitaLinkPacing {
    static constexpr const char *path="ux0:data/virtua-racing/linked-driving-windows.csv";
    VitaReports &reports;
    float hz{};
    uint32_t expected_serial{}, previous_refresh{};
    unsigned pending_tick{}, previous_tick{}, first_tick{};
    unsigned pictures{}, refreshes{}, longest{}, over_two{};

    void flush() {
        if (pictures) {
            VitaReportText row;
            row.print("%u,%u,%u,%u,%.3f,%.2f,%u,%u\n",first_tick,previous_tick,pictures,refreshes,
                      hz,hz*pictures/refreshes,longest,over_two);
            reports.submit(path,nullptr,row);
        }
        first_tick=previous_tick;
        pictures=refreshes=longest=over_two=0;
    }
public:
    explicit VitaLinkPacing(VitaReports &writer) : reports(writer) {}
    void start() {
        interrupt();
        if (sceDisplayGetRefreshRate(&hz)<0 || !(hz>0)) { hz=0; return; }
        VitaReportText header;
        header.print("first_tick,last_tick,pictures,refreshes,panel_hz,fps,longest_gap_refreshes,gaps_over_two\n");
        reports.submit(path,"ux0:data/virtua-racing/linked-driving-windows.tmp",header);
    }
    void interrupt() {
        flush();
        pending_tick=previous_tick=first_tick=0;
    }
    void submitted(unsigned tick) {
        if (!hz || (!pending_tick && !tick)) return;
        const auto latch=vr_screen_last_latch();
        if (pending_tick && latch.serial==expected_serial) {
            const uint32_t gap=latch.refresh-previous_refresh;
            if (previous_tick && gap) {
                ++pictures;
                refreshes+=gap;
                if (gap>longest) longest=gap;
                if (gap>2) ++over_two;
            } else {
                flush();
                first_tick=pending_tick;
            }
            previous_tick=pending_tick;
            previous_refresh=latch.refresh;
            if (refreshes>=0.75f*hz) flush();
        } else {
            interrupt();
        }
        if (!tick) interrupt();
        pending_tick=tick;
        expected_serial=latch.serial+1;
    }
};
