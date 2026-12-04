#include "vita_link_profile.h"
#include <algorithm>
#include <cstdio>

#include <psp2/kernel/clib.h>
extern "C" {
#include "../screen.h"
#include "third_party/arcade-lan/src/lan_udp.h"
}

extern "C" uint64_t vr_link_profile_latch_time(uint32_t *serial);
VitaLinkSample *vr_link_sample = nullptr;

// Count successful game datagrams without adding a clock read per socket call.
extern "C" size_t __real_lan_udp_receive(lan_socket,void *,size_t,lan_address *);
extern "C" bool __real_lan_udp_send(lan_socket,lan_address,const void *,size_t);
extern "C" size_t __wrap_lan_udp_receive(lan_socket socket,void *data,size_t size,lan_address *from)
{
    const auto got=__real_lan_udp_receive(socket,data,size,from);
    if (vr_link_sample && got) { ++vr_link_sample->rx_packets; vr_link_sample->rx_bytes+=got; }
    return got;
}
extern "C" bool __wrap_lan_udp_send(lan_socket socket,lan_address to,const void *data,size_t size)
{
    const bool ok=__real_lan_udp_send(socket,to,data,size);
    if (vr_link_sample && ok) { ++vr_link_sample->tx_packets; vr_link_sample->tx_bytes+=size; }
    return ok;
}

void VitaLinkSample::raster_view(int x,int y,int r,int b,unsigned count)
{
    submitted_polys+=count;
    for (unsigned i=0;i<view_count;++i) {
        auto &v=views[i];
        if (v.left==x && v.top==y && v.right==r && v.bottom==b) {
            v.polygons+=count;
            return;
        }
    }
    if (view_count<views.size()) views[view_count++]={x,y,r,b,count};
    else ++extra_views;
}

namespace {
constexpr unsigned window=300;
std::array<VitaLinkSample,window> rows;
VitaLinkSample interval, submitted;
uint32_t expected_serial{};
uint64_t last_submit{},last_display{};
unsigned used{},scene_course{}, submissions{}, rejected{};
bool linked{},finished[2]{};

bool save()
{
    const char *path=linked ? "ux0:data/virtua-racing/link-profile-0093-lan.csv" :
                              "ux0:data/virtua-racing/link-profile-0093-solo.csv";
    const char *temp=linked ? "ux0:data/virtua-racing/link-profile-0093-lan.tmp" :
                              "ux0:data/virtua-racing/link-profile-0093-solo.tmp";
    FILE *file=fopen(temp,"wb");
    if (!file) return false;
    fputs("frame,course,display_ms,submit_interval_ms,net_poll_ms,peer_sleep_ms,board_ms,board_ticks_per_frame,"
          "rollback_ticks,rollback_save_restore_ms,rollback_snapshot_kib,cpu_draw_ms,present_ms,cup_ms,"
          "submitted_poly_count,raster_wait_ms,band0_ms,band1_ms,band2_ms,band_passes,inline_worker_bands,"
          "lead_limit_hits,udp_rx_packets,udp_tx_packets,udp_rx_bytes,udp_tx_bytes,peer_wait_count,paused_ms,extra_viewports,viewport_rects_and_polys\n",file);
    for (unsigned i=0;i<used;++i) {
        const auto &s=rows[i];
        fprintf(file,"%u,%u,%.6f,%.6f,%.6f,%.6f,%.6f,%u,0,0,0,%.6f,%.6f,%.6f,%u,%.6f,%.6f,%.6f,%.6f,%u,%u,%u,%u,%u,%u,%u,%u,%.6f,%u,",
            i+1,scene_course,s.display_ns/1e6,s.submit_ns/1e6,s.net/1e6,s.peer_sleep/1e6,
            s.board/1e6,s.normal_ticks,s.draw/1e6,s.present/1e6,s.cup/1e6,s.submitted_polys,s.raster_wait/1e6,
            s.bands[0]/1e6,s.bands[1]/1e6,s.bands[2]/1e6,s.band_passes,s.inline_lanes,s.lead_hits,s.rx_packets,s.tx_packets,s.rx_bytes,s.tx_bytes,s.peer_waits,s.paused/1e6,s.extra_views);
        for (unsigned j=0;j<s.view_count;++j) {
            const auto &v=s.views[j];
            fprintf(file,"%s%d:%d:%d:%d=%u",j?"|":"",v.left,v.top,v.right,v.bottom,v.polygons);
        }
        fputc('\n',file);
    }
    bool ok=!ferror(file);
    if (fclose(file)!=0) ok=false;
    return ok && rename(temp,path)==0;
}
}

void vr_link_profile_phase(bool racing,bool multiplayer,unsigned course)
{
    if (racing && !finished[multiplayer]) {
        if (!vr_link_sample || linked!=multiplayer || course!=scene_course) {
            interval={}; expected_serial=0; used=submissions=rejected=0; last_submit=last_display=0;
            linked=multiplayer; scene_course=course; vr_link_sample=&interval;
        }
    } else vr_link_sample=nullptr;
}

void vr_link_profile_submit(uint64_t now)
{
    if (!vr_link_sample) return;
    uint32_t serial=0;
    const uint64_t display=vr_link_profile_latch_time(&serial);
    ++submissions;
    if (submissions==3 || submissions==599)
        sceClibPrintf("VR link profile latch: submits=%u samples=%u unmatched=%u expected=%u received=%u current=%u valid=%d\n",
            submissions,used,rejected,expected_serial,serial,vr_screen_last_latch().serial,int(display!=0));
    if (expected_serial && serial==expected_serial && display && display>last_display) {
        if (last_display && submitted.submit_ns) {
            submitted.display_ns=display-last_display;
            rows[used++]=submitted;
        }
        last_display=display;
    } else { last_display=0; ++rejected; }
    if (used==window) {
        const bool ok=save();
        sceClibPrintf("VR link frame profile: %s %u displayed pictures %s\n",linked?"LAN":"solo",used,ok?"saved":"write failed");
        finished[linked]=ok;
        vr_link_sample=nullptr;
        return;
    }
    submitted=interval;
    submitted.submit_ns=last_submit ? now-last_submit : 0;
    last_submit=now;
    expected_serial=vr_screen_last_latch().serial+1;
    interval={};
}
