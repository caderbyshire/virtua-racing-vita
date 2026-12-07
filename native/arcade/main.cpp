void stop_cabinet_workers();
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr/thread.h>
#include "src/host/regions.h"
#include "src/host/game_host.h"
#include "src/rt/rec_rt.h"
#include "src/games/script.h"
#include "src/games/vr/gameplay.h"
#include "reference_drive.h"
#ifdef VR_LINK_SOUND_WAIT_TRACE
#include "vita_sound_wait_trace.h"
#endif
#include "linked_play.h"
#if defined(VR_LINK_SOUND_AB) || defined(VR_LINK_SOUND_ORACLE)
#include "vita_link_sound.h"
#endif
#ifdef VR_BOARD_TICK_PROFILE
#include "vita_tick_profile.h"
#endif
#ifdef VR_LAN_FRAME_PROFILE
#include "vita_link_profile.h"
#endif

#include "vita_host_stack.h"
#include "vita_renderer_timing.h"
#include "vita_stalls.h"
#ifdef VR_LINK_DRIVE_REPORT
#include "vita_link_pacing.h"
#endif
#ifdef VR_VITA_GXM
#include "vita_gpu.h"
#endif
#include <SDL3/SDL.h>
#include <psp2/ctrl.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <malloc.h>
#include <sys/stat.h>
#include <psp2/kernel/threadmgr/thread.h>
#include <psp2/display.h>
#include <psp2/power.h>
#include <array>
#include <cstring>
#include <optional>
// Keep the original game stack capacity. Both stack pointers must stay in
// the running thread's registered range even when the kernel preempts it.
static constexpr size_t game_stack_bytes = 12u << 20;
static constexpr size_t host_stack_bytes = 512u << 10;
#ifdef VR_ENHANCED_GXM
#include <psp2/appmgr.h>
#include "vita_enhanced_trace.h"
#include "src/host/input_replay.h"
#include <ctime>
bool vr_enhanced_recording=false;
bool vr_enhanced_measure=false;
uint64_t vr_enhanced_model_ns=0;
#endif
extern "C" {
#include "../screen.h"
unsigned vr_sound_missing_pc(void);
unsigned int _newlib_heap_size_user=(176u << 20)-game_stack_bytes;
extern const SceSize sceUserMainThreadStackSize=game_stack_bytes+host_stack_bytes;
}

static void sample_pad(model1 &machine, const SceCtrlData &pad, bool viewing_scores, const VitaControls &keys, game::vr::camera_cycle &camera)
{
    uint32_t held=pad.buttons;
    if (viewing_scores) held &= ~(SCE_CTRL_SELECT | SCE_CTRL_SQUARE);
    uint8_t cabinet=0,shifter=0;
    using C=VitaControls;
    if(keys.held(C::coin,held))cabinet|=1;
    if(keys.held(C::start,held))cabinet|=0x10;
    if(keys.held(C::red,held))cabinet|=0x20;
    if(keys.held(C::blue,held))cabinet|=0x40;
    if(keys.held(C::yellow,held))cabinet|=0x80;
    if(keys.held(C::green,held))shifter|=1;
    if(keys.held(C::shift_down,held))shifter|=0x10;
    if(keys.held(C::shift_up,held))shifter|=0x20;
    machine.m_inputs[0]=uint8_t(~cabinet);
    machine.m_inputs[1]=uint8_t(~shifter);
    machine.set_analog_input(0,keys.right_stick?pad.rx:pad.lx);
    machine.set_analog_input(1,keys.pedal(C::accelerate,held,pad.ry));
    machine.set_analog_input(2,keys.pedal(C::brake,held,pad.ry));
    const auto phase=machine.work_ram()[0x1138];
    machine.set_rear_view(keys.held(C::rear,held) && (phase==0x12 || phase==0x14));
    camera.update(machine,keys.held(C::cycle,held));
}

static bool clean_baseline=false;
static int baseline_fps=60;
struct VitaGridTiming {
    unsigned upload_count=0, dma_count=0;
    uint64_t upload_ns=0;
    unsigned pictures=0,samples=0;
    uint64_t draw_ns=0,scene_ns=0,raster_us=0,sort_ns=0;
    model1::drawing_sample::grid_geometry geometry;
};

static bool save_race_pacing(VitaReports &reports,unsigned course, unsigned racers, const VitaSettings &graphics, const char *renderer_name,
                             bool benchmark,const char *work_timing,uint64_t sort_ns,unsigned sort_samples,const std::array<VRPacing,2> &prerace,const VitaGridTiming &grid,
                             const VitaRendererTiming *renderer_trial)
{
    const auto &p=vr_display_pacing;
    if (!p.frames || p.last_ns<=p.first_ns) return false;
    const double fps=1.0e9*p.frames/(p.last_ns-p.first_ns);
    const char *path=benchmark ? "ux0:data/virtua-racing/arcade-benchmark.txt" : "ux0:data/virtua-racing/arcade-pacing.txt";
    const char *temp=benchmark ? "ux0:data/virtua-racing/arcade-benchmark.tmp" : "ux0:data/virtua-racing/arcade-pacing.tmp";
    if (clean_baseline) {
        path=graphics.fps==30 ? "ux0:data/virtua-racing/baseline-" ARCADE_VERSION "-30.txt" : "ux0:data/virtua-racing/baseline-" ARCADE_VERSION ".txt";
        temp=graphics.fps==30 ? "ux0:data/virtua-racing/baseline-" ARCADE_VERSION "-30.tmp" : "ux0:data/virtua-racing/baseline-" ARCADE_VERSION ".tmp";
    }
    VitaReportText file;
    char timing[128];
    snprintf(timing,sizeof(timing),"%.2f fps, %llu missed refreshes, longest gap %lu, %u latch or timing errors",
             fps,(unsigned long long)p.missed,(unsigned long)p.longest,p.errors);
    bool wrote=file.print("Arcade course %u, %u human racer(s), %u presentation intervals\n%s\n"
        "Draw distance %s, car detail %s\nBuild %s, renderer %s\n",course,racers,p.frames,timing,
        graphics.distance_label(),graphics.detailed_cars?"high":"arcade",ARCADE_VERSION,renderer_name)>0
        && (!work_timing || file.print("%s",work_timing)>=0);
    if (clean_baseline && grid.upload_count)
        wrote &= file.print("Grid cabinet uploads %u DMA / %u pictures, mean %llu us\n", grid.dma_count,
                            grid.upload_count,(unsigned long long)(grid.upload_ns/grid.upload_count/1000))>0;
    if (sort_samples)
        wrote &= file.print("Driving polygon sort %llu us/picture (%u sampled pictures)\n",
                            (unsigned long long)(sort_ns/sort_samples/1000),sort_samples)>0;
    if (grid.samples)
        wrote &= file.print("Grid polygon sort %llu us/picture (%u sampled pictures)\n",
                            (unsigned long long)(grid.sort_ns/grid.samples/1000),grid.samples)>0;
    constexpr const char *scenes[]={"Course select","Starting grid"};
    if (p.target_gap==2)
        wrote &= file.print("30 FPS target, two panel refreshes per picture. Early intervals: selection %u, grid %u, driving %u\n",
                            prerace[0].early,prerace[1].early,p.early)>0;
    for (unsigned i=0;i<prerace.size();++i) {
        const auto &scene=prerace[i];
        if (scene.frames && scene.last_ns>scene.first_ns)
            wrote &= file.print("%s %.2f fps over %u intervals, %llu missed refreshes, longest gap %u, %u latch or timing errors\n",
                             scenes[i],1e9*scene.frames/(scene.last_ns-scene.first_ns),scene.frames,
                             (unsigned long long)scene.missed,unsigned(scene.longest),scene.errors)>0;
    }
    if (grid.samples)
        wrote &= file.print("Grid CPU draw %llu us/picture, 3D scene %llu us including %llu us raster (%u sampled pictures)\n",
                         (unsigned long long)(grid.draw_ns/grid.samples/1000),
                         (unsigned long long)(grid.scene_ns/grid.samples/1000),
                         (unsigned long long)(grid.raster_us/grid.samples),grid.samples)>0;
    if (grid.samples && grid.geometry.models) {
        const auto &g=grid.geometry;
        wrote &= file.print("Grid model time %llu us/picture, including pit crew %llu us/picture (%u of %u submissions)\n"
                              "Grid indexed vertex setup %llu us/picture, four-wide %u of %u vertices, %u queued for projection\n",
                         (unsigned long long)(g.models_ns/grid.samples/1000),
                         (unsigned long long)(g.crew_ns/grid.samples/1000),g.crew,g.models,
                         (unsigned long long)(g.vertices_ns/grid.samples/1000),g.packed,g.vertices,g.deferred)>0;
    }
    if (renderer_trial) {
        for (auto mode : {VitaRendererTiming::Mode::cpu_picture,VitaRendererTiming::Mode::cabinet_polygons}) {
            const auto i=unsigned(mode);
            wrote &= file.print("Grid renderer trial %s: %llu panel refreshes over %u intervals\n",
                             VitaRendererTiming::name(mode),(unsigned long long)renderer_trial->refreshes[i],
                             renderer_trial->measured[i])>0;
        }
    }
    if (!wrote || !reports.submit(path,temp,file)) return false;
    sceClibPrintf("VR arcade race pacing: %u intervals, %s\n",p.frames,timing);
    return true;
}

// Solo cabinet settings are separate from the factory ROM and the host's linked settings.
static constexpr const char *solo_path="ux0:data/virtua-racing/solo-eeprom.bin";
static constexpr const char *startup_path="ux0:data/virtua-racing/arcade-startup.txt";

struct VitaRunClock {
    int (*get)();
    int (*set)(int);
    int requested,previous;
    std::optional<int> result;
    VitaRunClock(int (*read)(),int (*write)(int),int target,bool request_on_zero=false)
        : get(read), set(write), requested(target), previous(read()) {
        if ((previous>0 && previous<target) || (request_on_zero && previous==0))
            result=set(target);
    }
    ~VitaRunClock() {
        if (result && *result==0 && previous>0 && get()==requested) set(previous);
    }
};
struct VitaRaceWork {
    uint64_t board=0,draw=0,display=0,sound_wait=0;
    uint64_t upload_ns=0,panel_ns=0;
    uint64_t trial_cpu_ns=0,trial_dma_ns=0;
    unsigned scale_samples=0,dma_copies=0,sound_catchups=0;
    unsigned steps=0,pictures=0,sort_samples=0;
    uint64_t sort_ns=0;
};

static void format_scale_work(char *dest,size_t capacity,const VitaRaceWork &w)
{
    if (!w.scale_samples) { dest[0]=0; return; }
    snprintf(dest,capacity,"Cabinet image upload %llu us, GXM panel draw through completion %llu us (%u pictures)\n"
                           "Live picture copies CPU %u, DMA %u, startup medians CPU %llu us, DMA %llu us\n",
             (unsigned long long)(w.upload_ns/w.scale_samples/1000),(unsigned long long)(w.panel_ns/w.scale_samples/1000),
             w.scale_samples,w.scale_samples-w.dma_copies,w.dma_copies,
             (unsigned long long)(w.trial_cpu_ns/1000),(unsigned long long)(w.trial_dma_ns/1000));
}

static bool save_scene_pacing(VitaReports &reports,unsigned phase,const VRPacing &p,const VitaRaceWork &w,const VitaGridTiming &detail,
                             const char *renderer,int target)
{
    if (p.frames!=120 || p.last_ns<=p.first_ns || !w.steps || !w.pictures) return false;
    const bool results=phase==0x1c;
    const char *temp=results ? "ux0:data/virtua-racing/arcade-results.tmp" : "ux0:data/virtua-racing/arcade-attract.tmp";
    const char *path=results ? "ux0:data/virtua-racing/arcade-results.txt" : "ux0:data/virtua-racing/arcade-attract.txt";
    VitaReportText file;
    bool ok=file.print("Build %s, %s phase %02x, renderer %s, target %d FPS\n"
                         "%.2f fps over %u intervals, %llu missed refreshes, longest gap %u, %u latch or timing errors\n"
                         "Board %llu us/update (%u updates), draw %llu us/picture, present including wait %llu us/picture (%u pictures)\n",
                    ARCADE_VERSION,results ? "results" : "demo",phase,renderer,target,1e9*p.frames/(p.last_ns-p.first_ns),p.frames,
                    (unsigned long long)p.missed,unsigned(p.longest),p.errors,
                    (unsigned long long)(w.board/w.steps/1000),w.steps,(unsigned long long)(w.draw/w.pictures/1000),
                    (unsigned long long)(w.display/w.pictures/1000),w.pictures)>0;
    char scale[300];
    format_scale_work(scale,sizeof(scale),w);
    ok &= file.print("%s",scale)>=0;
    if (detail.samples) ok &= file.print("Sampled 3D scene %llu us/picture, models %llu us/picture, raster %llu us/picture (%u samples)\n",
                        (unsigned long long)(detail.scene_ns/detail.samples/1000),
                        (unsigned long long)(detail.geometry.models_ns/detail.samples/1000),
                        (unsigned long long)(detail.raster_us/detail.samples),detail.samples)>0;
    if (detail.samples) ok &= file.print("Polygon sort %llu us/picture (%u sampled pictures)\n",
                        (unsigned long long)(detail.sort_ns/detail.samples/1000),detail.samples)>0;
    return ok && reports.submit(path,temp,file);
}

static void record_memory(VitaReportText &log,unsigned frame)
{
    const auto heap=mallinfo();
    SceKernelFreeMemorySizeInfo free{};
    free.size=sizeof(free);
    if (sceKernelGetFreeMemorySize(&free)>=0)
        log.print("memory frame=%u heap_used=%u heap_free=%u user_free=%d cdram_free=%d\n",
                frame,unsigned(heap.uordblks),unsigned(heap.fordblks),free.size_user,free.size_cdram);
}

using LoadingArt=std::unique_ptr<SDL_Texture,decltype(&SDL_DestroyTexture)>;

static bool show_loading(SDL_Renderer *renderer,LoadingArt &art,bool benchmark)
{
    if (!vr_screen_acquire()) return false;
    if (!art) {
        SDL_Surface *image=SDL_LoadPNG("app0:sce_sys/pic0.png");
        if (image) {
            art.reset(SDL_CreateTextureFromSurface(renderer,image));
            SDL_DestroySurface(image);
        }
    }
    SDL_SetRenderDrawColor(renderer,14,28,49,255);
    SDL_RenderClear(renderer);
    if (art) SDL_RenderTexture(renderer,art.get(),nullptr,nullptr);
    SDL_SetRenderScale(renderer,2,2);
    SDL_SetRenderDrawColor(renderer,235,241,248,255);
    if (benchmark) {
        SDL_RenderDebugText(renderer,18,220,"Benchmark: automatic driving");
        SDL_RenderDebugText(renderer,18,232,"Reopen after the run to play.");
    } else SDL_RenderDebugText(renderer,18,232,"Loading...");
    SDL_SetRenderScale(renderer,1,1);
    return vr_screen_present(renderer);
}

static unsigned lit_samples(const bitmap_rgb32 &picture)
{
    unsigned count=0;
    for(int y=0;y<picture.height();y+=8)
        for(int x=0;x<picture.width();x+=8)
            if (picture.data()[y*picture.width()+x]&0xffffff) ++count;
    return count;
}

// Use the same RGB byte order as the cabinet reference capture. This runs
// only in the deterministic comparison, outside interactive play and timing.
static uint32_t cabinet_picture_crc(const bitmap_rgb32 &picture)
{
    std::vector<uint32_t> rgb(picture.data(),picture.data()+picture.width()*picture.height());
    for (auto &pixel : rgb) pixel &= 0xffffff;
    return SDL_crc32(0,rgb.data(),rgb.size()*sizeof(rgb[0]));
}
static bool save_solo(model1 &machine,std::vector<uint8_t> &snapshot)
{
    const auto *words=machine.eeprom_words();
    for(unsigned i=0;i<64;i++) {
        snapshot[2*i]=uint8_t(words[i]);
        snapshot[2*i+1]=uint8_t(words[i]>>8);
    }
    const char *tmp="ux0:data/virtua-racing/solo-eeprom.tmp";
    FILE *f=fopen(tmp,"wb");
    if(!f)return false;
    const bool wrote=fwrite(snapshot.data(),1,128,f)==128;
    const bool closed=fclose(f)==0;
    return wrote && closed && rename(tmp,solo_path)==0;
}

// A LiveArea launch has no command line. Claim a valid request before the race so
// an interrupted benchmark never restarts itself when the game is opened again.
static bool take_benchmark_request(VRReferenceDrive &drive,bool &whole_race,bool &through_results)
{
    const char *path="ux0:data/virtua-racing/benchmark-once.txt";
    FILE *file=fopen(path,"rb");
    if (!file) return false;
    char name[32];
    size_t size=fread(name,1,sizeof(name),file);
    const bool valid_read=!ferror(file) && size<sizeof(name);
    fclose(file);
    while (size && (name[size-1]=='\n' || name[size-1]=='\r')) --size;
    std::string_view course(name,size);
    whole_race=course.starts_with("full-");
    through_results=course.starts_with("results-");
    if (whole_race) course.remove_prefix(5);
    if (through_results) course.remove_prefix(8);
    return valid_read && drive.select_course(course) && remove(path)==0;
}

int main(int argc,char **argv)
{
    mkdir("ux0:data", 0777);
    mkdir("ux0:data/virtua-racing", 0777);
    bool test=false,compare=false,want_link=false,link_test=false,link_results=false,link_pack=false;
    bool wait_for_peer_entry=false;
    bool demo_test=false,compare_cpu=false,compare_results=false,compare_smooth=false;
    bool slow_board_test=false,memory_test=false,full_race_test=false;
#ifdef VR_VITA_GXM
    bool gpu_test=false,display_test=false;
#endif
    unsigned test_host=0;
    std::string target, test_scenario;
    VRReferenceDrive cabinet("ux0:data/virtua-racing");
    for(int i=0;i<argc;i++) {
        if(!strcmp(argv[i],"--arcade-link")) want_link=true;
        std::string option=argv[i];
        if (option.starts_with("--arcade-link-test") && option.ends_with(",results")) {
            link_results=true;
            option.resize(option.size()-8);
        }
        if (option.starts_with("--arcade-link-test") && option.ends_with(",pack")) {
            link_pack=true;
            option.resize(option.size()-5);
        }
        constexpr std::string_view host_option="--arcade-link-test-host";
        if (option==host_option || option.starts_with("--arcade-link-test-host=")) {
            want_link=link_test=true;
            wait_for_peer_entry=option.ends_with("=peer-first");
            if (option==host_option || wait_for_peer_entry) test_host=2;
            else if (option.size()==host_option.size()+2 && option.back()>='2' && option.back()<='8')
                test_host=unsigned(option.back()-'0');
            else return 2;
        }
        if(!strcmp(argv[i],"--arcade-link-test")) want_link=link_test=true;
        constexpr std::string_view direct="--arcade-join=", direct_test="--arcade-link-test=";
        const std::string_view argument=option;
        if(argument.starts_with(direct) || argument.starts_with(direct_test)) {
            want_link=true;
            link_test=argument.starts_with(direct_test);
            target=argument.substr(link_test ? direct_test.size() : direct.size());
        }
        if(!strcmp(argv[i],"--arcade-test")) test=true;
#ifdef VR_VITA_GXM
        if(argument=="--arcade-test=gxm" || argument=="--arcade-test=gxm-display") {
            gpu_test=test=true; display_test=argument.ends_with("-display"); continue;
        }
#endif
#ifdef VR_ENHANCED_GXM
        if (argument=="--arcade-test=enhanced-control" || argument=="--arcade-test=enhanced-trial" ||
            argument=="--arcade-test=enhanced-sanity" || argument=="--arcade-test=enhanced-reference") continue;
#endif
        if(argument=="--arcade-test=demo") {
            demo_test=true;
        } else if(argument.starts_with("--arcade-test=full-")) {
            if (!cabinet.select_course(argument.substr(sizeof("--arcade-test=full-")-1))) return 2;
            full_race_test=test=true;
        } else if(argument=="--arcade-test=memory") {
            test=memory_test=true;
        } else if(argument=="--arcade-test=slow-board") {
            slow_board_test=test=true;
        } else if(argument.starts_with("--arcade-test=")) {
            if (!cabinet.select_course(argument.substr(sizeof("--arcade-test=")-1))) return 2;
            test=true;
        }
        if(argument=="--arcade-compare") compare=true;
        if(argument.starts_with("--arcade-compare-smooth=")) {
            if (!cabinet.select_course(argument.substr(sizeof("--arcade-compare-smooth=")-1))) return 2;
            compare=compare_cpu=compare_smooth=true;
        }
        if(argument.starts_with("--arcade-compare-cpu=")) {
            if (!cabinet.select_course(argument.substr(sizeof("--arcade-compare-cpu=")-1))) return 2;
            compare=compare_cpu=true;
        }
        if(argument.starts_with("--arcade-compare-results=")) {
            if (!cabinet.select_course(argument.substr(sizeof("--arcade-compare-results=")-1))) return 2;
            compare=compare_cpu=compare_results=true;
        }
        if(argument.starts_with("--arcade-compare=")) {
            if (!cabinet.select_course(argument.substr(sizeof("--arcade-compare=")-1))) return 2;
            compare=true;
        }
    }
    if (FILE *preset=fopen("app0:baseline.txt","r")) {
        char mode[32]{};
        if (fgets(mode,sizeof(mode),preset) && strncmp(mode,"locked-30",9)==0) baseline_fps=30;
        fclose(preset);
        clean_baseline=!demo_test && !test && !compare && !want_link;
    }
    bool whole_benchmark=false,results_benchmark=false;
#ifdef VR_ENHANCED_GXM
    const bool paired_pkg=VitaEnhancedTrace::exists("app0:enhanced-pair.txt") && !test && !compare && !want_link;
    bool sanity=false;
    unsigned visual_checks=0;
    int sanity_grid_start=0;
    unsigned pair_id=0, finish_time=0;
    bool bench_pass=paired_pkg, gpu_pass=paired_pkg && VitaEnhancedTrace::exists(VitaEnhancedTrace::next_pass);
    for (int i=1;i<argc;++i) {
        std::string_view arg(argv[i]);
        if (arg=="--arcade-test=enhanced-sanity" || arg=="--arcade-test=enhanced-reference") {
            sanity=bench_pass=true;
            gpu_pass=arg.ends_with("sanity");
        }
        if (arg=="--arcade-test=enhanced-control" || arg=="--arcade-test=enhanced-trial") {
            bench_pass=true;
            gpu_pass=arg.ends_with("trial");
        }
    }
#ifdef VR_GXM_STAGE_TRACE
    // Dedicated timing bubble runs the recorded Enhanced race on its first launch.
    if (!sanity) bench_pass=gpu_pass=true;
    vita_stage_main=SDL_GetCurrentThreadID();
#endif
    if (bench_pass) {
        clean_baseline=whole_benchmark=true;
        baseline_fps=60;
        cabinet.select_course("big-forest");
    }
    if (paired_pkg) {
        if (gpu_pass) {
            FILE *flag=fopen(VitaEnhancedTrace::next_pass,"r");
            if (!flag) return 25;
            bool ok=fscanf(flag,"%u",&pair_id)==1 && pair_id;
            fclose(flag);
            if (!ok) return 25;
        } else pair_id=static_cast<unsigned>(std::time(nullptr));
    }
    VitaEnhancedTrace enhanced_trace(bench_pass && !sanity,gpu_pass);
    if (sanity && !cabinet.open()) return 26;
#endif
#if defined(VR_LAN_FRAME_PROFILE) || defined(VR_BOARD_TICK_PROFILE)
    // A fresh timing bubble drives Big Forest once. Launch it again to host normally.
    bool profile_solo=true;
#ifdef VR_BOARD_TICK_PROFILE
    const char *profile_path = vr_tick_solo_path;
#else
    const char *profile_path = "ux0:data/virtua-racing/link-profile-0093-solo.csv";
#endif
    if (FILE *saved=fopen(profile_path,"rb")) {
        profile_solo=false; fclose(saved);
    }
#else
    constexpr bool profile_solo=false;
#endif
    const bool benchmark=!demo_test && !test && !compare && !want_link && (profile_solo || clean_baseline || take_benchmark_request(cabinet,whole_benchmark,results_benchmark));
    whole_benchmark=benchmark && whole_benchmark;
    results_benchmark=benchmark && results_benchmark;
    const bool scripted=test || benchmark;
    if (scripted) test_scenario=cabinet.course==0 ? "intermediate" : cabinet.course==1 ? "alternate" : "";
    if (test || compare) {
        if (freopen("ux0:data/virtua-racing/arcade-stderr.log","w",stderr)) setvbuf(stderr,nullptr,_IONBF,0);
    }
    SDL_Window *window=nullptr;
    SDL_Renderer *renderer=nullptr;
    VitaRunClock arm(scePowerGetArmClockFrequency,scePowerSetArmClockFrequency,444);
    VitaRunClock bus(scePowerGetBusClockFrequency,scePowerSetBusClockFrequency,222);
    VitaRunClock xbar(scePowerGetGpuXbarClockFrequency,scePowerSetGpuXbarClockFrequency,166);
    if (FILE *log=fopen(startup_path,"w")) {
        fprintf(log,"Virtua Racing Arcade %s\ncpu_before_mhz=%d cpu_active_mhz=%d\nOpening the display\n",
                ARCADE_VERSION,arm.previous,scePowerGetArmClockFrequency());
        fprintf(log,"Graphics bus %d MHz, system bus %d MHz, game thread affinity %08x\n",
                scePowerGetGpuXbarClockFrequency(),scePowerGetBusClockFrequency(),
                unsigned(sceKernelGetThreadCpuAffinityMask(sceKernelGetThreadId())));
        fprintf(log,"Before game clocks, graphics bus %d MHz, system bus %d MHz\n",xbar.previous,bus.previous);
        if (benchmark) fprintf(log,"One-shot race benchmark, course %d, %s\n",cabinet.course,whole_benchmark?"complete driving phase":results_benchmark?"600 drive intervals and results":"600 display intervals");
        fclose(log);
    }
    SceKernelThreadInfo info{};
    info.size=sizeof(info);
    const int stack_status=sceKernelGetThreadInfo(sceKernelGetThreadId(),&info);
    const uintptr_t base=reinterpret_cast<uintptr_t>(info.stack);
    const uintptr_t here=reinterpret_cast<uintptr_t>(&info);
    const bool stack_ok=stack_status>=0 && info.stackSize>=int(game_stack_bytes+host_stack_bytes)
        && here>=base+game_stack_bytes && here<base+size_t(info.stackSize);
    if (FILE *log=fopen(startup_path,"a")) {
        fprintf(log,"Registered thread stack %d bytes, game %u bytes, layout %s\n",
                info.stackSize,unsigned(game_stack_bytes),stack_ok?"ready":"invalid");
        fclose(log);
    }
    if (!stack_ok) return 1;
    rec::set_vita_game_stack({static_cast<uint8_t *>(info.stack),game_stack_bytes});
    if(!vr_screen_open(&window,&renderer)) return 1;
    LoadingArt loading_art{nullptr,SDL_DestroyTexture};
    if (!show_loading(renderer,loading_art,benchmark)) return 1;
    // Some OLED units report zero even when GXM is drawing. Issue the normal
    // per-game request and record its status separately from clock readback.
    VitaRunClock gpu_clock(scePowerGetGpuClockFrequency,scePowerSetGpuClockFrequency,222,true);
    if (FILE *log=fopen(startup_path,"a")) {
        fprintf(log,"GPU clock after display startup: initial=%d target=%d ",gpu_clock.previous,gpu_clock.requested);
        if (gpu_clock.result) fprintf(log,"setter=%d ",*gpu_clock.result);
        else fprintf(log,"setter=skipped ");
        fprintf(log,"readback=%d\n",scePowerGetGpuClockFrequency());
        fclose(log);
    }
#ifdef VR_VITA_GXM
    if (gpu_test) {
        auto device=make_vita_gpu();
        bool passed=bool(device);
#ifdef VR_VITA_GXM_PRESENT
        if (passed && display_test) {
            static thread_local volatile unsigned raster_lane=7;
            const volatile unsigned *worker_lane=nullptr;
            unsigned worker_initial=0;
            VitaWorker worker("Raster storage check");
            raster_lane=13;
            auto inspect=[&] {
                worker_initial=raster_lane;
                worker_lane=&raster_lane;
                raster_lane=19;
            };
            passed=worker.start(inspect);
            if (passed) {
                worker.wait();
                passed=worker_initial==7 && raster_lane==13 && worker_lane!=&raster_lane;
            }
            sceClibPrintf("VR graphics worker thread-local storage %s\n",passed?"isolated":"shared");
        }
        if (passed && display_test) passed=check_vita_scanout(*device);
#endif
        device.reset();
        vr_screen_acquire();
        loading_art.reset();
        vr_screen_close(window,renderer);
        if (passed && display_test) {
            SceKernelFreeMemorySizeInfo before{},after{};
            before.size=after.size=sizeof(before);
            passed=sceKernelGetFreeMemorySize(&before)>=0;
            for (int i=0;passed && i<4;++i) {
                if (!vr_screen_open(&window,&renderer)) { passed=false; break; }
                passed=show_loading(renderer,loading_art,false) && vr_screen_acquire();
                SceDisplayFrameBuf submitted{},current{};
                submitted.size=current.size=sizeof(submitted);
                passed=passed && sceDisplayGetFrameBuf(&submitted,SCE_DISPLAY_SETBUF_IMMEDIATE)>=0;
                loading_art.reset();
                vr_screen_close(window,renderer);
                passed=passed && sceDisplayGetFrameBuf(&current,SCE_DISPLAY_SETBUF_IMMEDIATE)>=0 &&
                    current.base!=submitted.base;
                passed=passed && sceKernelGetFreeMemorySize(&after)>=0 && before.size_cdram==after.size_cdram;
            }
            sceClibPrintf("VR screen reopen test %s, CDRAM before %d after %d\n",
                passed?"passed":"failed",before.size_cdram,after.size_cdram);
        }
        sceClibPrintf("VR native polygon self-test %s\n",passed?"passed":"failed");
        SDL_Quit();
        return passed ? 0 : 7;
    }
#endif
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
    SDL_AudioSpec spec={SDL_AUDIO_S16,2,m1audio::OUT_RATE};
    SDL_AudioStream *audio=nullptr;
    if(SDL_InitSubSystem(SDL_INIT_AUDIO)) audio=SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&spec,nullptr,nullptr);
    bool audio_primed=false;
    if (audio) SDL_PauseAudioStreamDevice(audio);
#ifdef VR_BUNDLED_ARCADE
    const std::string arcade_dir="app0:arcade";
    const char *data_help="Rebuild and reinstall your personal VPK.";
#else
    const std::string arcade_dir="ux0:data/virtua-racing/arcade";
    const char *data_help="Copy the arcade data supplied with this build.";
#endif
    auto regions=load_regions(arcade_dir,game::id{"vr"});
    struct ProgramRange {
        const char *name;
        std::vector<uint8_t> model1::regions::*region;
        unsigned offset,bytes,crc;
    };
    static constexpr ProgramRange programs[]={
#include "vr-program-identity.inc"
    };
    for (const auto &program:programs) {
        const auto &data=regions.*program.region;
        if (data.size()>=size_t(program.offset)+program.bytes &&
            SDL_crc32(0,data.data()+program.offset,program.bytes)==program.crc) continue;
        if (FILE *log=fopen(startup_path,"a")) {
            fprintf(log,"The %s program differs from this Vita build. %s\n",program.name,data_help);
            fclose(log);
        }
        VitaMenu message(renderer);
        if (message.begin("ARCADE DATA")) {
            message.text(36,191,data_help,26);
            message.text(36,233,std::string(program.name)+".bin",23);
            message.footer({{"Circle","Close"}});
            if (message.finish() && !scripted && !compare && !link_test) for (;;) {
                SceCtrlData pad{};
                if (sceCtrlPeekBufferPositive(0,&pad,1)>0 && (pad.buttons&SCE_CTRL_CIRCLE)) break;
                SDL_Delay(16);
            }
        }
        return 10;
    }
    const uint32_t fingerprint=arcade_fingerprint(regions);
    bool race_core_set=false;
    auto machine=std::make_unique<model1>(std::move(regions));
    machine->use_reference_tgp_rounding();
    machine->set_original_cabinet(true);
#ifdef VR_VITA_GXM
    auto gpu=make_vita_gpu();
    if (FILE *log=fopen(startup_path,"a")) {
        fprintf(log,"Native GXM polygon renderer %s\n",gpu ? "ready" : "unavailable");
        if (gpu) fprintf(log,"Cabinet polygon edges: %s\n",gpu->integer_edge_rows ? "integer rows" : "fractional edges");
        if (gpu) fprintf(log,"Cabinet texture upload %s, CPU %llu us DMA %llu us per 496x384 image\n",
                         gpu->dma_upload?"DMA":"CPU",(unsigned long long)gpu->upload_cpu_us,
                         (unsigned long long)gpu->upload_dma_us);
        fclose(log);
    }
    machine->set_gpu3d(gpu.get());
    machine->set_gpu3d_on(bool(gpu));
    if (test || compare) machine->m_gpu3d_check=compare ? 1 : 30;
#endif
    auto settings=load_file(arcade_dir+"/93c45.bin",game::id{"vr"});
    uint16_t *eeprom=machine->eeprom_words();
    if (settings.size()!=128 || !eeprom) return 2;
    const bool interactive=!scripted && !compare && !link_test;
    const bool solo_session=interactive || benchmark;
    machine->overlap_vita_sound=solo_session || compare_results;
    bool load_saved_cabinet=solo_session;
#ifdef VR_ENHANCED_GXM
    if (bench_pass) load_saved_cabinet=false;
#endif
    if(load_saved_cabinet) if(FILE *f=fopen(solo_path,"rb")) {
        std::array<uint8_t,128> saved{};
        if(fread(saved.data(),1,saved.size(),f)==saved.size() && fgetc(f)==EOF &&
           saved[0]==0x45 && saved[1]==0x53 && saved[2]==0x41 && saved[3]==0x47)
            std::copy(saved.begin(),saved.end(),settings.begin());
        fclose(f);
    }
    for (size_t word=0;word<64;word++)
        eeprom[word]=uint16_t(settings[2*word]) | uint16_t(settings[2*word+1])<<8;
    VitaSettings graphics;
    if (!compare
#ifdef VR_ENHANCED_GXM
        && !bench_pass
#endif
    ) graphics.load();
#ifdef VR_ENHANCED_GXM
    if (bench_pass) { graphics.enhanced_gxm=gpu_pass; graphics.show_fps=false; graphics.shape=0; }
#endif
    if (clean_baseline) { graphics.fps=baseline_fps; graphics.renderer3d=0; graphics.brightness=graphics.gamma=100; }
    if(interactive)graphics.controls.load();
    game::vr::camera_cycle camera;
    graphics.diagnostic_rendering=test || (compare && !compare_cpu);
    graphics.apply(*machine,audio);
    auto host=make_game_host();
    host_context context{*machine,"ux0:data/virtua-racing","app0:",graphics.pc_style};
    context.settings_changed=[]{};
    context.standalone_cabinet=true;
    if(solo_session) {
        host->load_settings({{"lod",graphics.detailed_cars?"off":"on"},{"draw_distance",graphics.distance_key()}});
        host->start(context);
        if(interactive) game::vr::set_standalone(*machine);
        game::vr::set_monitor_type(*machine,graphics.shape==1 ? 0 : 1);
        if(graphics.pc_style) game::vr::set_coin_setting(*machine,game::vr::FREE_PLAY);
    }
    const bool indexed_meshes=machine->prepare_vita_meshes();
    if (FILE *log=fopen(startup_path,"a")) {
        fprintf(log,"Prepared polygon index %s\n",indexed_meshes?"matched":"unavailable");
        fclose(log);
    }
    machine->enable_sound();
    machine->set_smooth(compare_smooth || (!compare && graphics.fps==60));
    auto pack_driver=link_pack ? game::make_auto_play(game::id{"vr"},"linked-pack",0,false) : nullptr;
    using PackFile=std::unique_ptr<FILE,decltype(&fclose)>;
    PackFile pack_trace(link_pack ? fopen("ux0:data/virtua-racing/linked-pack.csv","w") : nullptr,&fclose);
    int pack_first_crossing=0, pack_last_crossing=0;
    if (link_pack) {
        if (!pack_trace || !pack_driver) return 2;
        fputs("tick,slot,lap,road_segment,x,z,kmh\n",pack_trace.get());
    }
    auto script=scripted ? game::make_auto_play(game::id{"vr"},test_scenario,12345,false) : nullptr;
#ifdef VR_ENHANCED_GXM
    if (bench_pass && !sanity) {
        // Playback requires one indexed load per tick. The desktop driver did the navigation.
        script=input_replay::recorded_scenario("app0:big-forest-finish.m1input",game::id{"vr"},"OLED full race");
        if (!script) return 27;
    }
#endif
    if(script) script->prepare(*machine);
    machine->reset();
    rec::attach(machine->cpu(),"vr");
    machine->run_cpu=[](int cycles){rec::run(cycles);};
    sceClibPrintf("VR arcade startup: %u ROM functions, original TGP %d, audio %d\n",(unsigned)rec_table_size,(int)machine->tgp_is_lle(),audio!=nullptr);
    if(compare && !cabinet.open()) return 2;
    // The cabinet stores its physical monitor type in EEPROM word 5.
    bool quit=false, service_pending=false, service_active=false;
    int service_pulse=0;
    VRHalfRate half_rate{};
    uint64_t last=SDL_GetTicks();
#ifdef VR_VITA_GXM_PRESENT
    static constexpr const char *trial_path="ux0:data/virtua-racing/renderer-trial-once.txt";
    bool trial_armed=false;
    if (solo_session) if (!clean_baseline) if (FILE *marker=fopen(trial_path,"rb")) {
        fclose(marker);
        trial_armed=true;
    }
#endif
    uint64_t next_frame=SDL_GetTicksNS();
    constexpr uint64_t frame_ns=656ull*424*1000000000/16000000;
    uint64_t last_picture=0;
    const uint64_t session_started=SDL_GetTicksNS();
    unsigned pictures=0, startup_sample=0;
    constexpr unsigned sample_seconds[]={0,2,10,30};
    bool awaiting_picture=solo_session;
    bool solo_boot=interactive;
    const VitaRendererTiming *renderer_trial=nullptr;
#ifdef VR_VITA_GXM_PRESENT
    model1::gpu_parts native_parts;
    auto direct_start_view=machine->vita_picture_view();
    bool present_enabled=bool(gpu), scale_cpu_picture=bool(gpu);
    VitaRendererTiming calibration;
    bool on_trial_grid=false;
    unsigned scaled_pictures=0;
    unsigned direct_frames=0,direct_checks=0,direct_differences=0;
#endif
    int peak=0;
    uint64_t board_ns=0, render_ns=0, display_ns=0;
    unsigned timed_steps=0, timed_pictures=0;
    VitaRaceWork race_work, scene_work;
    bool previous_grid_upload=false;
    VitaGridTiming scene_detail;
    std::array<bool,256> scene_attempted{};
    std::array<VRPacing,2> prerace{};
    VitaGridTiming grid_timing;
    unsigned prerace_phase=0;
    LinkedPlay link;
    VitaMenu menu(renderer);
    int menu_selection=0;
    std::string link_notice;
    int race_ticks=0, join_inputs=0, linked_frames=0, results_frames=0;
    const char *race_renderer="CPU";
    bool measuring_race=false, pacing_saved=false, pacing_attempted=false;
    unsigned full_checkpoint=0,full_peak_kmh=0;
    // Follow the original state machine through an official result on every course.
    // Big Forest also spends the other credit and returns to the attract rankings.
    constexpr unsigned full_phases[]={0x10,0x12,0x14,0x1c,0x10,0x12,0x14,0x1c,0x03};
    std::array<unsigned char,256> phase_updates{}, phase_pictures{};
    unsigned memory_pass=0;
    int result_code=0;
    uint32_t consumed_buttons=0;
    bool sound_after_picture=false;
    int sound_sample_frame=-1, sound_sample_phase=0;
    const auto record_sound=[&](VitaReportText &log,int frame,int phase) {
        const auto &sound=machine->sound_work();
        log.print("frame=%d phase=%02x audio_jobs=%u audio_worker_lines=%u audio_worker_us=%llu audio_wait_us=%llu\n",
                frame,phase,sound.jobs,sound.threaded_lines,(unsigned long long)(sound.work_ns/1000),
                (unsigned long long)(sound.wait_ns/1000));
    };
    const auto submit_audio=[&](bool skip_boot) {
#if defined(VR_LINK_SOUND_CONTINUATION) && defined(VR_LINK_SOUND_ORACLE)
        vr_sound_tape_submit(*machine);
#endif
        auto &samples=machine->m_audio_out;
        if(test || compare) for(int16_t v:samples) peak=std::max(peak,std::abs(int(v)));
        if(audio && !skip_boot && !samples.empty()) {
            SDL_PutAudioStreamData(audio,samples.data(),int(samples.size()*sizeof(int16_t)));
            // Queue roughly three cabinet updates before starting playback.
            if (!audio_primed && SDL_GetAudioStreamQueued(audio)>=m1audio::OUT_RATE*4/20)
                audio_primed=SDL_ResumeAudioStreamDevice(audio);
        }
        samples.clear();
    };
    VitaReports reports;
    VitaStalls stalls(reports,benchmark,solo_session,ARCADE_VERSION);
    const auto finish_pending_audio=[&] {
        const uint64_t start=vr_display_pacing.active ? SDL_GetTicksNS() : 0;
#ifdef VR_LINK_SOUND_AB
        const uint64_t linked_wait=link.cabinet.active() ? SDL_GetTicksNS() : 0;
#endif
#ifdef VR_LINK_SOUND_WAIT_TRACE
        if (link.cabinet.active()) vr_sound_trace_tail(true);
#endif
#ifdef VR_ENHANCED_GXM
        const auto sound_start=bench_pass ? SDL_GetTicksNS() : 0;
#endif
        machine->finish_vita_sound();
#ifdef VR_ENHANCED_GXM
        if (sound_start) enhanced_trace.sound_ns+=SDL_GetTicksNS()-sound_start;
#endif
#ifdef VR_LINK_SOUND_WAIT_TRACE
        if (link.cabinet.active()) vr_sound_trace_tail(false);
#endif
#ifdef VR_LINK_SOUND_AB
        if (linked_wait) vr_link_sound_wait(SDL_GetTicksNS()-linked_wait);
#endif
        if (start) race_work.sound_wait+=SDL_GetTicksNS()-start;
        if (sound_sample_frame>=0) {
            { VitaReportText log;
                record_sound(log,sound_sample_frame,sound_sample_phase);
                reports.submit(startup_path,nullptr,log);
            }
            sound_sample_frame=-1;
        }
        submit_audio(false);
        sound_after_picture=false;
    };
#ifdef VR_LINK_DRIVE_REPORT
    VitaLinkPacing linked_pacing(reports);
#endif
#ifdef VR_LINK_SOUND_CONTINUATION
    link.finish_pending_audio=finish_pending_audio;
#endif
    uint64_t interval_board=0;
    unsigned interval_steps=0;
    for(int f=0;;) {
        SceCtrlData menu_pad{};
        const bool have_pad=sceCtrlPeekBufferPositive(0,&menu_pad,1)>0;
        if (have_pad) {
            consumed_buttons &= menu_pad.buttons;
            menu_pad.buttons &= ~consumed_buttons;
        }
        constexpr unsigned menu_combo=SCE_CTRL_SELECT | SCE_CTRL_TRIANGLE;
        const bool solo_menu=interactive && !link.cabinet.active();
        const bool direct=solo_menu && (menu_pad.buttons & menu_combo)==menu_combo;
        const bool opening_menu=want_link || direct || (solo_menu && (menu_pad.buttons & SCE_CTRL_UP));
        if (sound_after_picture && (opening_menu || !machine->vita_sound_may_continue())) {
            finish_pending_audio();
        }
        if (opening_menu) {
            bool home=!want_link && !direct;
            sceClibPrintf("VR menu: opened at arcade phase %02x\n",machine->read8(0x501138));
#ifdef VR_VITA_GXM_PRESENT
            calibration.interrupt();
#endif
            measuring_race=false;
            vr_display_pacing.active=false;
            vr_prerace_pacing={};
            prerace_phase=0;
            prerace={};
            if (audio) {
                SDL_PauseAudioStreamDevice(audio);
                SDL_ClearAudioStream(audio);
                audio_primed=false;
            }
            for (;;) {
                if (home) {
                    const auto region=game::vr::machine_setting::country;
                    const int old_country=game::vr::machine_setting_value(*machine,region);
                    int country=old_country;
                    auto result=menu.pause(*machine,graphics,*host,audio,menu_selection,country);
                    const bool changed=host->menu_closed()!=game_host::restart::none;
                    const bool country_changed=country!=old_country && game::vr::set_machine_setting(*machine,region,country);
                    const bool monitor_changed=game::vr::set_monitor_type(*machine,graphics.shape==1 ? 0 : 1);
                    if(changed || country_changed || monitor_changed || result==VitaMenu::Action::reset) {
                        if(!save_solo(*machine,settings)) sceClibPrintf("VR: could not save solo cabinet settings\n");
                        machine->reset();
                        machine->forget_camera();
                        solo_boot=awaiting_picture=true;
                        rec::attach(machine->cpu(),"vr");
                    }
                    machine->set_smooth(graphics.fps==60);
                    if(result==VitaMenu::Action::quit){quit=true;break;}
                    if(result==VitaMenu::Action::service){service_pending=true;solo_boot=false;break;}
                    if(result==VitaMenu::Action::reset)break;
                    if (result==VitaMenu::Action::exit) return 5;
                    if (result==VitaMenu::Action::resume) break;
                }
                auto result=link.lobby(*machine,menu,fingerprint,link_test,test_host,link_notice,target);
                target.clear();
                link_notice.clear();
                if (result==LinkedPlay::Result::exit) return 5;
                if (result==LinkedPlay::Result::race) {
                    solo_boot=false;
                    machine->set_original_cabinet(false);
                    machine->reset();
                    rec::attach(machine->cpu(),"vr");
#ifdef VR_LINK_SOUND_ORACLE
                    if (link_test) vr_sound_tape_start(*machine);
#endif
#ifdef VR_LINK_DRIVE_REPORT
                    linked_pacing.start();
#endif
#ifdef VR_LINK_SOUND_CONTINUATION
                    machine->overlap_vita_sound=true;
#endif
                    linked_frames=race_ticks=join_inputs=results_frames=0;
                    break;
                }
                if (!home) break;
            }
            if(quit)break;
            want_link=false;
            if (solo_boot && !show_loading(renderer,loading_art,false)) return 4;
            if (!link.cabinet.active())
                sceClibPrintf("VR menu: resumed solo at arcade phase %02x\n",machine->read8(0x501138));
            // The lobby's back/start and opening keys belong to the menu until released.
            if (sceCtrlPeekBufferPositive(0,&menu_pad,1)>0)
                consumed_buttons=menu_pad.buttons & (SCE_CTRL_UP | SCE_CTRL_CIRCLE | SCE_CTRL_CROSS | SCE_CTRL_START | menu_combo);
            next_frame=SDL_GetTicksNS();
            last_picture=0;
            half_rate={};
            continue;
        }
        const uint64_t now=SDL_GetTicksNS();
        // A cabinet refresh is 17.384 ms. Schedule the simulation on its own
        // clock and draw between game frames at the panel's vertical blanks.
        if (solo_boot && game::vr::in_attract_mode(*machine)) solo_boot=false;
        const bool skip_boot=solo_boot || (solo_session && graphics.pc_style && !link.cabinet.active() && !machine->past_boot());
        const bool step=compare || skip_boot || now>=next_frame
#ifdef VR_ENHANCED_GXM
            || sanity
#endif
            ;
        const bool capped=!compare && graphics.fps==30;
        uint32_t submit_after=0;
        bool draw_tick=false;
        bool comparison_done=false;
        constexpr unsigned scores_combo=SCE_CTRL_SELECT | SCE_CTRL_SQUARE;
        const bool viewing_scores=link.cabinet.active() && (menu_pad.buttons & scores_combo)==scores_combo;
#ifdef VR_LAN_FRAME_PROFILE
        vr_link_profile_phase(!viewing_scores && machine->work_ram()[0x1138]==0x14,
                              link.cabinet.active(),machine->work_ram()[0x1934]);
#endif
        if (step) {
            // The raw cabinet renderer runs inside run_frame(). Choose its picture
            // before entering the board, including on linked scanline updates.
            machine->set_arcade_skip_mode(capped);
            if (capped) {
                draw_tick=!skip_boot && vr_half_rate_picture(&half_rate,(uint32_t)sceDisplayGetVcount(),&submit_after);
                machine->set_arcade_draw_next(draw_tick);
            }
            ++f;
            if (now>next_frame+3*frame_ns) next_frame=now;
            next_frame+=frame_ns;
#ifdef VR_ENHANCED_GXM
            if (sanity) cabinet.input(*machine,f);
            else
#endif
            if(script) {
                auto input=script->frame(f,*machine);
                for(unsigned i=0;i<input.analog.size();i++) if(input.analog[i]>=0) machine->set_analog_input(i,input.analog[i]);
                for(int i=0;i<3;i++) machine->m_inputs[i]=uint8_t(~input.pressed[i]);
            } else if (compare) {
                // Feed the stock physical controls through the same bindings as solo play.
                const auto input=cabinet.controls(*machine,f);
                SceCtrlData pad{};
                pad.lx=input.wheel;
                pad.ly=pad.rx=pad.ry=128;
                pad.buttons=(input.coin?SCE_CTRL_SELECT:0)|(input.start?SCE_CTRL_START:0)|
                    (input.up?SCE_CTRL_RIGHT:0)|(input.gas?SCE_CTRL_RTRIGGER:0)|(input.brake?SCE_CTRL_LTRIGGER:0);
                sample_pad(*machine,pad,false,graphics.controls,camera);
            } else if(have_pad && !solo_boot) sample_pad(*machine,menu_pad,viewing_scores,graphics.controls,camera);
            if(interactive && !link.cabinet.active()) {
                if(service_pending && machine->past_boot()){service_pulse=10;service_pending=false;}
                if(service_pulse>0){machine->m_inputs[0]&=~0x04;--service_pulse;}
                if(machine->in_test_menu_mode()) {
                    service_active=true;
                    if(menu_pad.buttons&SCE_CTRL_DOWN)machine->m_inputs[0]&=~0x08;
                    if(menu_pad.buttons&SCE_CTRL_START)machine->m_inputs[0]&=~0x04;
                } else if(service_active) {
                    service_active=false;
                    if(!save_solo(*machine,settings))sceClibPrintf("VR: could not save service settings\n");
                }
            }
            if (link.cabinet.active()) {
                const auto phase=machine->read8(0x501138);
                if (link_test) {
                    // The other cabinet can initiate entry while this machine is still
                    // booting. Pulse Start on the join screens as well as in attract.
                    if(wait_for_peer_entry && phase==0x0d) {
                        sceClibPrintf("VR link: peer entered first, host reached phase 0d\n");
                        wait_for_peer_entry=false;
                    }
                    const bool can_enter=!wait_for_peer_entry && link.cabinet.running() && phase>=3 && phase<0x10;
                    if (can_enter) ++join_inputs;
                    const bool start=can_enter && join_inputs%100<8;
                    machine->m_inputs[0]=uint8_t(~(start ? 0x10 : 0));
                    machine->m_inputs[1]=0xff;
                    if (pack_driver && phase==0x14) {
                        const auto controls=pack_driver->frame(race_ticks+1,*machine);
                        for (int i=0;i<3;++i) machine->set_analog_input(i,controls.analog[i]);
                        machine->m_inputs[1]=uint8_t(~controls.pressed[1]);
                    } else {
                        machine->set_analog_input(0,128);
                        machine->set_analog_input(1,phase==0x14 && race_ticks<230 ? 192 : 56);
                        machine->set_analog_input(2,phase==0x14 && race_ticks>=230 ? 160 : 56);
                    }
                }
                const bool leaving=!link_test && (menu_pad.buttons & menu_combo)==menu_combo;
#ifdef VR_LINK_SOUND_CONTINUATION
                machine->defer_vita_sound_tail=!capped && !viewing_scores && last_picture;
                if (leaving && sound_after_picture) finish_pending_audio();
#endif
                if (leaving || !link.advance(*machine)) {
#ifdef VR_LINK_DRIVE_REPORT
                    linked_pacing.interrupt();
#endif
#ifdef VR_LINK_SOUND_CONTINUATION
                    if (sound_after_picture) finish_pending_audio();
#endif
                    link_notice=leaving ? "Left the race." : link.error();
                    sceClibPrintf("VR link: %s\n",link_notice.c_str());
                    link.cabinet.stop(*machine);
#ifdef VR_LINK_SOUND_WAIT_TRACE
                    vr_sound_trace_reset();
#endif
                    if (link_test) { result_code=6; break; }
                    for (size_t w=0;w<64;w++) eeprom[w]=settings[2*w] | uint16_t(settings[2*w+1])<<8;
                    game::vr::set_standalone(*machine);
                    machine->set_original_cabinet(true);
                    machine->reset();
                    machine->forget_camera();
                    solo_boot=awaiting_picture=true;
                    rec::attach(machine->cpu(),"vr");
                    want_link=true;
                    continue;
                }
#ifdef VR_LINK_DRIVE_REPORT
                if (link.paused_during_step) linked_pacing.interrupt();
#endif
                ++linked_frames;
                if(link_test && phase==0x14) ++race_ticks;
                if(link_test && (linked_frames%180==0 || (race_ticks>0 && race_ticks%30==0))) {
                    sceClibPrintf("VR link: tick %d phase %x participants %u course %u speeds %u %u z %08x %08x\n",
                        race_ticks,phase,machine->read8(0x40d826),machine->read8(0x501934),
                        machine->read32(0x400d14),machine->read32(0x400f94),
                        machine->read32(0x400d26),machine->read32(0x400fa6));
                }
                if (link_test && (race_ticks==120 || race_ticks==300)) {
                    const auto &view=machine->frame();
                    const char *path=race_ticks==120 ? "ux0:data/virtua-racing/link-moving.argb" : "ux0:data/virtua-racing/link-braking.argb";
                    if(FILE *out=fopen(path,"wb")) { fwrite(view.data(),4,size_t(view.width())*view.height(),out); fclose(out); }
                }
                if (pack_driver && phase==0x14) {
                    if (race_ticks==1 || race_ticks%12==0) {
                        const unsigned count=std::min<unsigned>(machine->read8(0x40d826),8);
                        for (unsigned i=0;i<count;++i) {
                            const unsigned base=0x400d00+i*0x280;
                            fprintf(pack_trace.get(),"%d,%u,%u,%u,%.3f,%.3f,%u\n",race_ticks,i,
                                machine->read8(base+0x70),machine->read32(base+0x30),
                                double(std::bit_cast<float>(machine->read32(base+0x1e))),
                                double(std::bit_cast<float>(machine->read32(base+0x26))),machine->read32(base+0x14));
                        }
                    }
                    const unsigned live=link.cabinet.racers();
                    unsigned minimum=255, maximum=0;
                    for (unsigned i=0;i<live;++i) {
                        const unsigned lap=machine->read8(0x400d70+i*0x280);
                        minimum=std::min(minimum,lap);
                        maximum=std::max(maximum,lap);
                    }
                    if (!pack_first_crossing && maximum>=1) pack_first_crossing=race_ticks;
                    if (!pack_last_crossing && minimum>=2) pack_last_crossing=race_ticks;
                    if (pack_last_crossing && race_ticks>=pack_last_crossing+90) {
                        sceClibPrintf("VR pack: flying lap from tick %d to %d, %u live cabinets\n",
                                      pack_first_crossing,pack_last_crossing,live);
                        break;
                    }
                    if (race_ticks>10000) { result_code=12; break; }
                } else if (pack_driver && race_ticks && phase==0x1c) { result_code=12; break; }
                if (link_test && !link_results && !link_pack && race_ticks==420) break;
                if (link_results && race_ticks>=420 && phase==0x1c && ++results_frames==120) {
                    sceClibPrintf("VR link: results with %d active cabinets after %d racing ticks\n",
                                  link.cabinet.racers(),race_ticks);
                    break;
                }
            } else {
                // The draw decision seals a normal frame. An overdue update can
                // instead continue this stream once, up to the next UART barrier.
                machine->defer_vita_sound_tail=solo_session && !skip_boot && graphics.fps==60 && last_picture;
                const bool race_step=vr_display_pacing.active;
                const unsigned phase=machine->work_ram()[0x1138];
                const bool scene_step=(phase==0x03 || phase==0x1c) && phase==prerace_phase && !scene_attempted[phase];
                const bool watch_step=solo_session && !link.cabinet.active() && (phase==0x12 || phase==0x14);
                const bool time_step=watch_step || race_step || scene_step || (interactive && startup_sample<std::size(sample_seconds));
                const uint64_t start=time_step?SDL_GetTicksNS():0;
                auto &updates=phase_updates[phase];
                const bool sample_board=test || (!clean_baseline && (interactive || benchmark) && (!scene_step || phase==0x1c) && phase!=0x10 && phase!=0x12);
#ifdef VR_LAN_FRAME_PROFILE
                const uint64_t profile_board_begin=vr_link_sample ? SDL_GetTicksNS() : 0;
#endif
#ifdef VR_BOARD_TICK_PROFILE
                vr_tick_begin(*machine,false);
                const bool legacy_sample = sample_board && !vr_board_tick;
#else
                const bool legacy_sample = sample_board;
#endif
                if (compare_smooth && (phase==0x12 || phase==0x14) && f%4==0) {
                    machine->run_frame();
                    const double fraction=double((f/4)%4)*0.25;
                    machine->render_smooth(double(machine->frame_number()-1)+fraction);
                    sceClibPrintf("VR smooth picture %02x %u %08x\n",phase,unsigned(f),cabinet_picture_crc(machine->frame()));
                } else if (legacy_sample && updates<32 && (++updates==8 || updates==32)) {
                    model1::simulation_sample sample;
                    const uint64_t begin=SDL_GetTicksNS();
                    machine->run_frame_profiled(sample);
                    const auto total=(SDL_GetTicksNS()-begin)/1000;
                    if (sample.valid) {
                        VitaReportText log;
                        log.print("game_stack_used=%u\n",unsigned(rec::vita_game_stack_used()));
                        record_memory(log,f);
                        log.print("frame=%d phase=%02x cpu_mhz=%d board_us=%llu v60_us=%lld tgp_us=%lld io_us=%lld audio_us=%lld capture_us=%lld tgp_calls=%d\n",
                            f,phase,scePowerGetArmClockFrequency(),(unsigned long long)total,
                            (long long)((sample.v60-sample.tgp)/1000),(long long)(sample.tgp/1000),
                            (long long)(sample.io/1000),(long long)(sample.audio/1000),(long long)(sample.capture/1000),sample.tgp_calls);
                        uint64_t native_requests=0,firmware_requests=0;
                        if (machine->racing_geometry_counts(native_requests,firmware_requests))
                            log.print("Racing geometry native=%llu firmware=%llu matrices_to_display=%llu car_projections=%llu rival_moves=%llu\n",
                                    (unsigned long long)native_requests,(unsigned long long)firmware_requests,
                                    (unsigned long long)machine->racing_matrix_copies(),
                                    (unsigned long long)machine->racing_car_projections(),
                                    (unsigned long long)machine->racing_rival_moves());
                        if (machine->vita_sound_pending()) {
                            sound_sample_frame=f;
                            sound_sample_phase=phase;
                        } else record_sound(log,f,phase);
                        reports.submit(startup_path,nullptr,log);
                    }
                } else machine->run_frame();
#ifdef VR_BOARD_TICK_PROFILE
                vr_tick_end(*machine);
#endif
#ifdef VR_LAN_FRAME_PROFILE
                if (vr_link_sample) {
                    vr_link_sample->board+=SDL_GetTicksNS()-profile_board_begin;
                    ++vr_link_sample->normal_ticks;
                }
#endif
                if (slow_board_test) SDL_Delay(25);
                if (time_step) {
                    const uint64_t elapsed=SDL_GetTicksNS()-start;
                    if (watch_step) { interval_board+=elapsed; ++interval_steps; }
                    board_ns+=elapsed; ++timed_steps;
                    if (scene_step) { scene_work.board+=elapsed; ++scene_work.steps; }
                    if (race_step) {
                        race_work.board+=elapsed;
                        ++race_work.steps;
                        if (machine->sound_work().continued) ++race_work.sound_catchups;
                    }
                }
            }
            if (!race_core_set) {
                const unsigned phase=machine->work_ram()[0x1138];
                if (phase==0x10 || phase==0x12 || phase==0x14)
                    race_core_set=sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(),SCE_KERNEL_CPU_MASK_USER_0)>=0;
            }
            const unsigned missing_sound=vr_sound_missing_pc();
            if (rec::fallback_count() || missing_sound!=UINT32_MAX) {
                char reason[96];
                snprintf(reason,sizeof(reason),"Missing compiled %s instruction at %06lx.",
                         missing_sound==UINT32_MAX ? "arcade" : "sound",
                         missing_sound==UINT32_MAX ? (unsigned long)rec::first_fallback_address() : (unsigned long)missing_sound);
                sceClibPrintf("VR: %s\n",reason);
                { VitaReportText log; log.print("%s\n",reason); reports.submit(startup_path,nullptr,log); }
                if (interactive && menu.begin("ARCADE PROGRAM")) {
                    menu.text(36,191,reason,28);
                    menu.footer({{"Circle","Close"}});
                    if (menu.finish()) for (;;) {
                        SceCtrlData pad{};
                        if (sceCtrlPeekBufferPositive(0,&pad,1)>0 && (pad.buttons&SCE_CTRL_CIRCLE)) break;
                        SDL_Delay(16);
                    }
                }
                result_code=10;
                break;
            }
            if (compare_results) machine->finish_vita_sound();
            if (compare && cabinet.trace) {
                comparison_done=cabinet.record(*machine,f);
                if (compare_results && comparison_done) {
                    if (!cabinet.close_recording()) return 11;
                    machine->set_smooth(true);
                    comparison_done=false;
                }
            }
            if (compare_results && !cabinet.trace) {
                machine->render_smooth(double(machine->frame_number()-1)+(f%4)*0.25);
                if (machine->work_ram()[0x1138]==0x1c) {
                    const auto &pcm=machine->m_audio_out;
                    sceClibPrintf("VR result frame %d RGB %08x stereo %u %08x\n",f,
                                  cabinet_picture_crc(machine->frame()),unsigned(pcm.size()),
                                  SDL_crc32(0,pcm.data(),pcm.size()*sizeof(pcm[0])));
                    comparison_done=++results_frames==160;
                }
            }
            if (compare && f<3000 && f%32==0 && game::vr::in_attract_mode(*machine))
                sceClibPrintf("VR demo frame %d RGB %08x\n",f,cabinet_picture_crc(machine->frame()));
            if (compare && f%16==0 && machine->read8(0x501138)==0x10)
                sceClibPrintf("VR course select frame %d RGB %08x\n",f,cabinet_picture_crc(machine->frame()));
            if (full_race_test && f>=3000) {
                const unsigned phase=machine->read8(0x501138);
                if (phase==0x14) full_peak_kmh=std::max(full_peak_kmh,machine->read32(0x400d14));
                if (phase==full_phases[full_checkpoint] &&
                    (phase!=0x03 || machine->camera()==0x005022d0)) {
                    const unsigned course=machine->read8(0x501934);
                    if ((full_checkpoint==1 && course!=unsigned(cabinet.course)) ||
                        (phase==0x1c && (!full_peak_kmh || !pacing_saved))) return 13;
                    sceClibPrintf("VR full race checkpoint %u phase %02x course %u frame %d peak %u km/h\n",
                                  full_checkpoint+1,phase,course,f,full_peak_kmh);
                    if (phase==0x1c) full_peak_kmh=0;
                    if (++full_checkpoint==(cabinet.course==2 ? std::size(full_phases) : 4u)) break;
                }
            }
#ifdef VR_ENHANCED_GXM
            if (sanity) {
                if (!sanity_grid_start && machine->work_ram()[0x1138]==0x12) sanity_grid_start=f;
                machine->finish_vita_sound();
                if (cabinet.record(*machine,f)) {
                    if (!cabinet.close_recording() || (gpu_pass && visual_checks!=3)) result_code=26;
                    break;
                }
            }
#endif
            sound_after_picture=machine->vita_sound_pending();
            if (!sound_after_picture) submit_audio(skip_boot);
        }
        // End the timing regression even if the drawing path skips every picture.
        if(slow_board_test && f>=480) {
            if(pictures<100) return 8;
            break;
        }
        if(skip_boot){next_frame=SDL_GetTicksNS();continue;}
        if(capped && !draw_tick) {
            if (!step) SDL_Delay(1);
            continue;
        }
        const auto &picture=machine->frame();
        if (!compare || comparison_done) {
            // Catch up a late board update only while a recent picture is on screen.
            // A slow board must still reach scanout, including on its first update.
            const uint64_t draw_time=SDL_GetTicksNS();
#if defined(VR_LINK_SOUND_CONTINUATION) && defined(VR_LINK_SOUND_ORACLE)
            // Exercise real no-picture tick pairs even on a fast emulator.
            if (link_test && step && race_ticks%8==1 && machine->vita_sound_may_continue()) {
                if (draw_time<next_frame) SDL_DelayNS(next_frame-draw_time);
#ifdef VR_LINK_SOUND_CATCHUP_AB
                vr_link_sound_skipped();
#endif
                continue;
            }
#endif
            if (
#ifdef VR_ENHANCED_GXM
                !sanity &&
#endif
                !compare && !capped && step && draw_time>=next_frame && last_picture &&
                draw_time-last_picture<2*frame_ns) {
#ifdef VR_LINK_SOUND_CATCHUP_AB
                if (link.cabinet.active()) vr_link_sound_skipped();
#endif
                continue;
            }
            if (sound_after_picture) machine->seal_vita_sound();
            const unsigned phase=machine->work_ram()[0x1138];
            const bool scene_picture=solo_session && !link.cabinet.active() && (phase==0x03 || phase==0x1c) &&
                                     !awaiting_picture && !scene_attempted[phase];
            const unsigned tracked_phase=solo_session && !link.cabinet.active() &&
                                         (scene_picture || phase==0x10 || phase==0x12) ? phase : 0;
            if (tracked_phase!=prerace_phase) {
                // The previous submission can still be queued. Attribute its latch
                // before changing phases and exclude the menu-to-grid transition gap.
                if (!vr_screen_acquire()) return 4;
                if (prerace_phase==0x10 || prerace_phase==0x12) prerace[prerace_phase==0x12]=vr_prerace_pacing;
                if (scene_picture) { scene_work={}; scene_detail={}; }
                if (tracked_phase==0x10) prerace={};
                if (tracked_phase==0x12) grid_timing={};
                vr_prerace_pacing={};
                vr_prerace_pacing.active=tracked_phase!=0;
                vr_prerace_pacing.target_gap=capped ? 2 : 1;
                vr_prerace_pacing.continuous=true;
                prerace_phase=tracked_phase;
            }
            auto &phase_count=phase_pictures[phase];
            const bool phase_sample=phase_count<32 && (++phase_count==8 || phase_count==32) && !clean_baseline &&
                                    (test || link_test || ((interactive || benchmark) && (!tracked_phase || tracked_phase==0x1c)));
            const bool race_picture=vr_display_pacing.active;
            const bool time_picture=race_picture || scene_picture || (interactive && startup_sample<std::size(sample_seconds));
            // Keep grid samples in memory until the race pacing report is written.
            auto &detail=scene_picture ? scene_detail : grid_timing;
            const bool grid_sample=!clean_baseline && (scene_picture || tracked_phase==0x12) && graphics.fps==60 && !machine->gpu3d_on() &&
                                   (detail.pictures++ % 16)==7;
            const bool driving_sort_sample=!clean_baseline && race_picture && (race_work.pictures%16)==7;
            machine->vita_draw.time_sort=grid_sample || driving_sort_sample;
            machine->vita_draw.sort_ns=0;
            if (grid_sample) machine->vita_draw.grid={};
            const bool watch_picture=solo_session && !link.cabinet.active() && (phase==0x12 || phase==0x14);
            const bool time_draw=watch_picture || time_picture || phase_sample || grid_sample;
#ifdef VR_ENHANCED_GXM
            vr_enhanced_measure=bench_pass && (phase==0x12 || phase==0x14);
            vr_enhanced_model_ns=0;
#ifdef VR_GXM_STAGE_TRACE
            vita_stage_active=vr_enhanced_measure && gpu_pass && !sanity;
            vita_cpu_stages={};
            machine->vita_draw.time_sort |= vita_stage_active;
            const auto stage_tiles_before=machine->m_work.tiles_ns;
#endif
            const auto vertex_before=gpu ? gpu->enhanced_vertices_ns : 0;
            const auto handed_before=machine->m_g3.handed;
#endif
            const uint64_t draw_started=(time_draw
#ifdef VR_LINK_SOUND_AB
                || link.cabinet.active()
#endif
#ifdef VR_LAN_FRAME_PROFILE
                || vr_link_sample
#endif
            ) ? SDL_GetTicksNS() : 0;
            const uint64_t tiles_before = phase_sample ? machine->m_work.tiles_ns : 0;
            const uint64_t scene_before = (phase_sample || grid_sample) ? machine->m_work.scene_3d_ns : 0;
            const bool verify_sample=phase_sample && test;
            machine->vita_draw.requested=grid_sample || (phase_sample && (test || !machine->gpu3d_on()));
            machine->vita_draw.cpu_replay_ns=machine->vita_draw.gpu_draw_ns=machine->vita_draw.gpu_record_ns=0;
            // The visual check visits one known interpolation pose per board tick.
            const double frac=
#ifdef VR_ENHANCED_GXM
                sanity ? 0.5 :
#endif
                std::clamp(1.0+(double(SDL_GetTicksNS())-double(next_frame))/double(frame_ns),0.0,1.0);
            const double moment=double(machine->frame_number())-1+frac;
#ifdef VR_VITA_GXM_PRESENT
            bool composed=false;
            using Mode=VitaRendererTiming::Mode;
            const bool direct_options=graphics.fps==60 && graphics.brightness==100 && graphics.gamma==100;
            const bool course_picture=phase==0x12 || phase==0x14;
            const bool trial_grid=solo_session && !link.cabinet.active() && phase==0x12 &&
                                  present_enabled && scale_cpu_picture && !machine->m_g3.wrong && direct_options;
            if (trial_grid && !on_trial_grid) {
                renderer_trial=nullptr;
                if (trial_armed && remove(trial_path)==0) {
                    trial_armed=false;
                    calibration=VitaRendererTiming(true);
                    renderer_trial=&calibration;
                }
            }
            on_trial_grid=trial_grid;
            const bool choice_pending=renderer_trial && !calibration.done();
            if (choice_pending && !trial_grid) calibration.finish();
            const bool calibrating=trial_grid && choice_pending && phase_count>=8 && !awaiting_picture;
            const bool enhanced=
#ifdef VR_ENHANCED_GXM
                graphics.enhanced_gxm && course_picture && direct_options && present_enabled && !viewing_scores && !awaiting_picture;
#else
                false;
#endif
            const bool cabinet_polygons=enhanced || (graphics.diagnostic_rendering && graphics.renderer3d==1) ||
                                        (calibrating && calibration.mode()==Mode::cabinet_polygons);
            if (!graphics.diagnostic_rendering) machine->set_gpu3d_on(enhanced || (calibrating && cabinet_polygons));
            const bool waiting_calibration=renderer_trial && !calibration.done();
#else
            constexpr bool waiting_calibration=false;
#endif
            if (!compare && graphics.fps==60 && machine->frame_number()) {
#ifdef VR_VITA_GXM_PRESENT
                if (present_enabled && machine->gpu3d_on() && !viewing_scores && !awaiting_picture &&
                    direct_options) {
                    gpu->set_gpu_polygons(course_picture && cabinet_polygons,course_picture && cabinet_polygons);
                    direct_start_view=machine->vita_picture_view();
                    machine->set_gpu3d_target(true);
#ifdef VR_ENHANCED_GXM
                    vr_enhanced_recording=enhanced;
#endif
                    const int result=machine->render_parts(moment,native_parts);
#ifdef VR_ENHANCED_GXM
                    vr_enhanced_recording=false;
#endif
                    machine->set_gpu3d_target(false);
                    composed=result==1;
                    if (!result) { machine->vita_draw.requested=false; continue; }
                } else
#endif
                machine->render_smooth(moment);
            }
            machine->vita_draw.requested=false;
#ifdef VR_VITA_GXM
            const auto &raster=machine->vita_draw;
            if (phase_sample && raster.cpu_replay_ns) {
                { VitaReportText log;
                    log.print("Same racing picture GPU %llu us (record %llu us), CPU %llu us\n",
                        (unsigned long long)(raster.gpu_draw_ns/1000),(unsigned long long)(raster.gpu_record_ns/1000),
                        (unsigned long long)(raster.cpu_replay_ns/1000));
                    reports.submit(startup_path,nullptr,log);
                }

            }
#endif
            const uint64_t draw_finished=draw_started ? SDL_GetTicksNS() : 0;
            machine->vita_draw.time_sort=false;
            if (driving_sort_sample) {
                ++race_work.sort_samples;
                race_work.sort_ns+=machine->vita_draw.sort_ns;
            }
            if (grid_sample) {
                detail.sort_ns+=machine->vita_draw.sort_ns;
                ++detail.samples;
                detail.draw_ns+=draw_finished-draw_started;
                detail.scene_ns+=machine->m_work.scene_3d_ns-scene_before;
                detail.raster_us+=machine->raster_us();
                auto &totals=detail.geometry;
                const auto &part=machine->vita_draw.grid;
                totals.crew_ns+=part.crew_ns; totals.models_ns+=part.models_ns;
                totals.vertices_ns+=part.vertices_ns; totals.crew+=part.crew;
                totals.models+=part.models; totals.vertices+=part.vertices; totals.packed+=part.packed;
                totals.deferred+=part.deferred;
            }
            if(time_picture)render_ns+=draw_finished-draw_started;
            // Start the one-shot measurement after the last calibration window.
            const bool racing=!compare && phase==0x14 && (whole_benchmark || !benchmark || (!waiting_calibration && phase_count>=32));
            const bool race_ended=whole_benchmark && measuring_race && !racing;
            if (race_ended) {
#ifdef VR_ENHANCED_GXM
                if (bench_pass && !sanity) finish_time=machine->read32(0x501168);
                if (bench_pass && !sanity && (phase!=0x19 || finish_time!=6658)) {
                    sceClibPrintf("VR GXM benchmark: race ended without a finishing time (phase %02x)\n",phase);
                    return 27;
                }
#endif
                // Include the final racing picture once the display has latched it.
                if (!vr_screen_acquire()) return 4;
                vr_display_pacing.active=false;
            }
            if (racing && !measuring_race) {
                if (benchmark) {
                    if (machine->read8(0x501934)!=cabinet.course) return 7;
                    board_ns=render_ns=display_ns=0;
                    timed_steps=timed_pictures=0;
                }
                vr_display_pacing={};
                race_work={};
                vr_display_pacing.active=true;
                vr_display_pacing.target_gap=capped ? 2 : 1;
                vr_display_pacing.continuous=whole_benchmark;
                pacing_saved=pacing_attempted=false;
            } else if ((racing || race_ended) && !vr_display_pacing.active && !pacing_attempted) {
                char work_timing[512]{};
                if (race_work.steps && race_work.pictures) snprintf(work_timing,sizeof(work_timing),
                    "Board %llu us/update (%u updates), draw %llu us/picture, present including wait %llu us/picture (%u pictures)\nSound completion after picture %llu us/update, %u catch-up updates shared a sound batch\n",
                    (unsigned long long)(race_work.board/race_work.steps/1000),race_work.steps,
                    (unsigned long long)(race_work.draw/race_work.pictures/1000),
                    (unsigned long long)(race_work.display/race_work.pictures/1000),race_work.pictures,
                    (unsigned long long)(race_work.sound_wait/race_work.steps/1000),race_work.sound_catchups);
                const size_t used=strlen(work_timing);
                format_scale_work(work_timing+used,sizeof(work_timing)-used,race_work);
                pacing_saved=save_race_pacing(reports,machine->read8(0x501934),std::max(1u,unsigned(machine->read8(0x40d826))),
                                              graphics,race_renderer,benchmark,work_timing,race_work.sort_ns,race_work.sort_samples,
                                              prerace,grid_timing,renderer_trial);
                prerace={};
                if (!pacing_saved) sceClibPrintf("VR arcade: could not save pacing report\n");
                { VitaReportText log; record_memory(log,f); reports.submit(startup_path,nullptr,log); }
                // Stop disk retries in this race if the memory card is full.
                pacing_attempted=true;
            }
            if (!racing) vr_display_pacing.active=false;
            measuring_race=racing;
            if (awaiting_picture && lit_samples(picture)) {
                awaiting_picture=false;
                loading_art.reset();
                if (interactive) sceClibPrintf("VR first game picture: phase %02x camera %08x\n",phase,machine->camera());
            }
            const uint64_t present_started=watch_picture ? SDL_GetTicksNS() : 0;
            if (capped && !viewing_scores && !awaiting_picture) {
                if (!vr_screen_acquire()) return 4;
                vr_screen_schedule_refresh(submit_after);
            }
            if (viewing_scores) {
                if (!link.show_scores(menu)) return 4;
            } else if (awaiting_picture) {
                if (!show_loading(renderer,loading_art,benchmark)) return 4;
            }
#ifdef VR_VITA_GXM_PRESENT
            else if (composed) {
                if (!vr_screen_acquire()) return 4;
                const bool check=!enhanced && ((direct_frames==0 && (test || phase==0)) || verify_sample || (test && (direct_frames+1)%100==0));
                const uint64_t begin=check ? SDL_GetTicksNS() : 0;
                bool ready=gpu->present(native_parts,graphics.shape!=1,graphics.shape==2,graphics.show_fps);
                bool have_reference=false;
                // The reference check needs the finished composition before reading scanout.
                if (ready && check) ready=vr_screen_finish_work();
#ifdef VR_ENHANCED_GXM
                const unsigned visual_bit=phase==0x12 ? 1 : 2;
                const bool capture_pose=(phase==0x12 && f==sanity_grid_start+30) ||
                                        (phase==0x14 && f==cabinet.green+324);
                if (sanity && ready && enhanced && capture_pose && !(visual_checks&visual_bit) &&
                    machine->m_g3.handed!=handed_before) {
                    if (!vr_screen_acquire()) return 26;
                    SceDisplayFrameBuf front{};
                    front.size=sizeof(front);
                    if (sceDisplayGetFrameBuf(&front,SCE_DISPLAY_SETBUF_IMMEDIATE)<0 ||
                        !vr_screen_owns_buffer(front.base) || front.width!=960 || front.height!=544 ||
                        front.pitch<960 || front.pixelformat!=SCE_DISPLAY_PIXELFORMAT_A8B8G8R8) return 26;
                    if (!VitaEnhancedTrace::picture(phase,"panel",static_cast<uint32_t*>(front.base),960,544,front.pitch)) return 26;
                    machine->set_gpu3d_on(false);
                    machine->redraw_vita_reference(moment,direct_start_view);
                    machine->set_gpu3d_on(true);
                    if (!VitaEnhancedTrace::picture(phase,"cabinet",picture.data(),picture.width(),picture.height(),picture.width())) return 26;
                    sceClibPrintf("VR fixed-pose check: phase %02x board tick %d, interpolation 0.5\n",phase,f);
                    visual_checks|=visual_bit;
                }
#endif
                if (ready) ++direct_frames;
                if (ready && check) {
                    const uint64_t submitted=SDL_GetTicksNS();
                    machine->set_gpu3d_on(false);
                    machine->redraw_vita_reference(moment,direct_start_view);
                    have_reference=true;
                    const uint64_t redrawn=SDL_GetTicksNS();
                    machine->set_gpu3d_on(!machine->m_g3.wrong);
                    ready=vr_screen_check_arcade(picture.data(),picture.width(),picture.height(),graphics.shape!=1,graphics.shape==2,graphics.show_fps,test);
                    ++direct_checks;
                    if (!ready) ++direct_differences;
                    const uint64_t submit_ns=submitted-begin;
                    const uint64_t reference_ns=redrawn-submitted;
                    const uint64_t scale_ns=vr_screen_last_scale_ns();
                    { VitaReportText log;
                        log.print("GXM scanout frame=%u phase=%02x %s compose_us=%llu cpu_redraw_us=%llu last_cpu_scale_us=%llu\n",
                                direct_frames,phase,ready?"matched":"differed",(unsigned long long)(submit_ns/1000),
                                (unsigned long long)(reference_ns/1000),(unsigned long long)(scale_ns/1000));
                        reports.submit(startup_path,nullptr,log);
                    }

                }
                if (!ready) {
                    present_enabled=false;
                    if (!have_reference) {
                        machine->set_gpu3d_on(false);
                        machine->redraw_vita_reference(moment,direct_start_view);
                        machine->set_gpu3d_on(!machine->m_g3.wrong);
                    }
                    if (!vr_screen_arcade(picture.data(),picture.width(),picture.height(),graphics.shape!=1,graphics.shape==2,graphics.show_fps)) return 4;
                }
            }
            else if (scale_cpu_picture && !compare &&
                     graphics.brightness==100 && graphics.gamma==100 &&
                     picture.width()==496 && picture.height()==384) {
                if (!vr_screen_acquire()) return 4;
                const bool wide=graphics.shape!=1,fit=graphics.shape==2;
                VitaScaleSample previous;
                VitaRaceWork *work=scene_picture ? &scene_work : race_picture ? &race_work : nullptr;
                bool ready=gpu->present_cpu_picture(picture.data(),wide,fit,graphics.show_fps,(work || (clean_baseline && previous_grid_upload)) ? &previous : nullptr,phase);
                if (clean_baseline && ready && previous_grid_upload && previous.upload_ns) {
                    ++grid_timing.upload_count; grid_timing.dma_count+=previous.used_dma; grid_timing.upload_ns+=previous.upload_ns;
                }
                previous_grid_upload=ready && phase==0x12;
                if (work && work->pictures && previous.panel_ns) {
                    work->upload_ns+=previous.upload_ns;
                    work->panel_ns+=previous.panel_ns;
                    work->dma_copies+=previous.used_dma;
                    work->trial_cpu_ns=previous.trial_cpu_ns;
                    work->trial_dma_ns=previous.trial_dma_ns;
                    ++work->scale_samples;
                }
                if (ready && !clean_baseline && !scaled_pictures && (test || phase==0)) {
                    ready=vr_screen_check_arcade(picture.data(),496,384,wide,fit,graphics.show_fps,test);
                    { VitaReportText log;
                        log.print("CPU picture with GXM display scaling %s\n",ready?"matched":"differed");
                        reports.submit(startup_path,nullptr,log);
                    }
                }
                if (ready) ++scaled_pictures;
                else {
                    scale_cpu_picture=false;
                    if (!vr_screen_arcade(picture.data(),496,384,wide,fit,graphics.show_fps)) return 4;
                }
            }
#endif
            else if (!vr_screen_arcade(picture.data(),picture.width(),picture.height(),graphics.shape!=1,graphics.shape==2,graphics.show_fps)) return 4;
#ifdef VR_VITA_GXM_PRESENT
            if (calibrating && present_enabled && scale_cpu_picture) {
                const auto latch=vr_screen_last_latch();
                calibration.add(latch.serial,latch.refresh);
            }
            if (choice_pending && calibration.done()) {
                VitaReportText log;
                log.print("Grid diagnostic winner %s during arcade phase %02x. Display refreshes / intervals:",
                    VitaRendererTiming::name(calibration.mode()),phase);
                for (unsigned i=0;i<calibration.refreshes.size();++i)
                    log.print(" %s %llu/%u",VitaRendererTiming::name(Mode(i)),
                        (unsigned long long)calibration.refreshes[i],calibration.measured[i]);
                log.print("\n");
                reports.submit(startup_path,nullptr,log);
            }
            race_renderer=composed && present_enabled ? VitaRendererTiming::name(cabinet_polygons ? Mode::cabinet_polygons : Mode::arm_plane)
                                                      : (machine->gpu3d_on() ? "GXM readback" : "CPU");
#else
            race_renderer=machine->gpu3d_on() ? "GXM readback" : "CPU";
#endif
#ifdef VR_LINK_DRIVE_REPORT
            if (link.cabinet.active()) {
                const bool measure_pack=!link_pack || (pack_first_crossing && !pack_last_crossing);
                linked_pacing.submitted(measure_pack && !viewing_scores && phase==0x14 ? unsigned(linked_frames) : 0);
            }
#endif
            const uint64_t previous_picture=last_picture;
            last_picture=SDL_GetTicksNS();
#ifdef VR_ENHANCED_GXM
#ifdef VR_GXM_STAGE_TRACE
            vita_stage_active=false;
            vita_cpu_stages.sort=machine->vita_draw.sort_ns;
            vita_cpu_stages.tiles=machine->m_work.tiles_ns-stage_tiles_before;
            if (machine->m_g3.handed!=handed_before)
                vita_cpu_stages.record=uint64_t(machine->m_g3.rec_ms*1e6+0.5);
#endif
            if (bench_pass && !sanity) enhanced_trace.submit(phase,f,interval_steps,interval_board,vr_enhanced_model_ns,
                gpu ? gpu->enhanced_vertices_ns-vertex_before : 0,draw_finished-draw_started,
                composed && present_enabled && enhanced && machine->m_g3.handed!=handed_before);
            vr_enhanced_measure=false;
#endif
#ifdef VR_LINK_SOUND_WAIT_TRACE
            if (link.cabinet.active()) vr_sound_trace_picture();
#endif
#ifdef VR_LAN_FRAME_PROFILE
            if (vr_link_sample) {
                vr_link_sample->draw+=draw_finished-draw_started;
                vr_link_sample->present+=last_picture-draw_finished;
                vr_link_profile_submit(last_picture);
            }
#endif
#ifdef VR_LINK_SOUND_AB
            if (link.cabinet.active() && !viewing_scores) vr_link_sound_present(draw_finished-draw_started);
#endif
            stalls.picture(watch_picture ? phase : 0,f,previous_picture,last_picture,interval_board,interval_steps,
                          watch_picture ? draw_finished-draw_started : 0,watch_picture ? last_picture-present_started : 0);
            interval_board=0;
            interval_steps=0;
            if (time_picture) { display_ns+=last_picture-draw_finished; ++timed_pictures; }
            if (race_picture) {
                race_work.draw+=draw_finished-draw_started;
                race_work.display+=last_picture-draw_finished;
                ++race_work.pictures;
            }
            if (scene_picture) {
                scene_work.draw+=draw_finished-draw_started;
                scene_work.display+=last_picture-draw_finished;
                // Drain the last submission before reading the 120 display intervals for this scene.
                if (++scene_work.pictures==121) {
                    if (!vr_screen_acquire()) return 4;
                    scene_attempted[phase]=true;
                    const bool saved=save_scene_pacing(reports,phase,vr_prerace_pacing,scene_work,scene_detail,race_renderer,graphics.fps);
                    if (!saved) sceClibPrintf("VR arcade: could not save pacing for phase %02x\n",phase);
                    if ((demo_test && phase==0x03) || (results_benchmark && phase==0x1c)) {
                        result_code=saved && (!results_benchmark || pacing_saved) ? 0 : 11;
                        break;
                    }
                }
            }
            if (phase_sample) {
                VitaReportText log;
                log.print("picture=%u phase=%02x draw_us=%llu present_us=%llu\n",pictures+1,phase,
                    (unsigned long long)((draw_finished-draw_started)/1000),
                    (unsigned long long)((last_picture-draw_finished)/1000));
                if (graphics.fps==60) log.print("backdrop_worker=%u backdrop_us=%llu backdrop_wait_us=%llu raster_us=%llu\n",
                    unsigned(machine->vita_draw.overlapped),(unsigned long long)(machine->vita_draw.backdrop_ns/1000),
                    (unsigned long long)(machine->vita_draw.wait_ns/1000),(unsigned long long)machine->raster_us());
                if (graphics.fps==60) log.print("list_objects=%d drawn_quads=%d tile_decode_us=%llu scene_walk_us=%llu\n",
                    machine->frame_quads(),machine->drawn_vita_quads(),(unsigned long long)((machine->m_work.tiles_ns-tiles_before)/1000),
                    (unsigned long long)((machine->m_work.scene_3d_ns-scene_before)/1000));
                reports.submit(startup_path,nullptr,log);
            }
            ++pictures;
            if (startup_sample<std::size(sample_seconds) &&
                last_picture-session_started>=uint64_t(sample_seconds[startup_sample])*1000000000) {
                ++startup_sample;
                SceDisplayFrameBuf front{};
                front.size=sizeof(front);
                const int status=sceDisplayGetFrameBuf(&front,SCE_DISPLAY_SETBUF_IMMEDIATE);
                { VitaReportText log;
                    log.print("time_ms=%llu board=%d pictures=%u phase=%02x lit_samples=%u front=%dx%d pitch=%u game_buffer=%d display=%08x board_us=%llu draw_us=%llu present_us=%llu\n",
                        (unsigned long long)((last_picture-session_started)/1000000),f,pictures,machine->read8(0x501138),
                        lit_samples(picture),(int)front.width,(int)front.height,(unsigned)front.pitch,
                        vr_screen_owns_buffer(front.base),(unsigned)status,
                        (unsigned long long)(board_ns/std::max(1u,timed_steps)/1000),
                        (unsigned long long)(render_ns/std::max(1u,timed_pictures)/1000),
                        (unsigned long long)(display_ns/std::max(1u,timed_pictures)/1000));
                    reports.submit(startup_path,nullptr,log);
                }
            }
        }
        if (demo_test && f>=2400) return 7;
        if (compare && f==(compare_results ? 26000 : 6500) && !comparison_done) return 3;
        if(step && (test || compare) && (f==1 || f%300==0)) {
            uint64_t now=SDL_GetTicks();
            if(f%300==0) {
                uint32_t hash=2166136261u;
                for(int i=0;i<picture.width()*picture.height();i++) hash=(hash^picture.data()[i])*16777619u;
                sceClibPrintf("VR arcade capture %d pixel-hash %08x, audio peak %d\n",f,hash,peak);
                peak=0;
            }
            sceClibPrintf("VR arcade frame %d phase %x interval-ms %u kmh %u fallback %u\n",f,
                machine->read8(0x501138),(unsigned)(now-last),machine->read32(0x400d14),(unsigned)rec::fallback_count());
            last=now;
        }
        if(step && test && (f==3600 || f==3900)) {
            const char *file=f==3600 ? "ux0:data/virtua-racing/arcade-grid.argb" : "ux0:data/virtua-racing/arcade-race.argb";
            if(FILE *out=fopen(file,"wb")) {
                fwrite(picture.data(),4,size_t(picture.width())*picture.height(),out);
                fclose(out);
            }
        }
        if (comparison_done) {
            if (!cabinet.close_recording()) { result_code=11; break; }
            const bool pixels_match=vr_screen_check_arcade(picture.data(),picture.width(),picture.height(),
                                                           graphics.shape!=1,graphics.shape==2,graphics.show_fps,true);
            sceClibPrintf("VR arcade scanout comparison: %s\n",pixels_match?"matched":"failed");
            if (!pixels_match) return 9;
        }
        if (memory_test && f>=3900 && pacing_saved) {
            if (!vr_screen_acquire()) return 4;
            ++memory_pass;
            { VitaReportText log;
                log.print("Completed race memory pass %u ",memory_pass);
                record_memory(log,f);
                reports.submit(startup_path,nullptr,log);
            }
            if (memory_pass==4) break;
            if (audio) { SDL_PauseAudioStreamDevice(audio); SDL_ClearAudioStream(audio); audio_primed=false; }
            machine->reset();
            rec::attach(machine->cpu(),"vr");
            script=game::make_auto_play(game::id{"vr"},test_scenario,12345,false);
            script->prepare(*machine);
            f=0;
            vr_display_pacing={};
            measuring_race=pacing_saved=pacing_attempted=false;
            phase_updates.fill(0); phase_pictures.fill(0);
            next_frame=SDL_GetTicksNS();
            last_picture=0;
            continue;
        }
        if(comparison_done || (script && !full_race_test && !results_benchmark && (benchmark || f>=3900) && pacing_saved)) break;
        if(script && f>=((full_race_test || whole_benchmark || results_benchmark) ? 26000 : 6500)) return 7;
    }
#ifdef VR_LINK_DRIVE_REPORT
    linked_pacing.interrupt();
#endif
#ifdef VR_ENHANCED_GXM
    if (bench_pass && !sanity && (!vr_screen_acquire() || !enhanced_trace.finish(pair_id,finish_time))) result_code=24;
#endif
    stalls.finish();
    if (!reports.finish()) {
        sceClibPrintf("VR could not save all session reports\n");
        if (test || benchmark || compare) result_code=7;
    }
    machine->finish_vita_sound();
#ifdef VR_LINK_SOUND_ORACLE
#ifdef VR_LINK_SOUND_CONTINUATION
    vr_sound_tape_submit(*machine);
#endif
    if (!result_code && link_test && !vr_sound_tape_check(*machine)) result_code=15;
#endif
    if(test && timed_steps && timed_pictures)
        sceClibPrintf("VR timings: board %u us/step, smooth draw %u us/picture, display wait and submit %u us/picture\n",
            unsigned(board_ns/timed_steps/1000), unsigned(render_ns/timed_pictures/1000), unsigned(display_ns/timed_pictures/1000));
#ifdef VR_VITA_GXM
    if ((test || compare) && machine->m_g3.differ) result_code=9;
    if (FILE *log=fopen(startup_path,"a")) {
        const auto &g=machine->m_g3;
        fprintf(log,"GXM frames=%llu checked=%llu different=%llu fallback=%llu failed=%llu\n",
            (unsigned long long)g.pictures,(unsigned long long)g.checked,(unsigned long long)g.differ,
            (unsigned long long)g.cpu_fallback,(unsigned long long)g.failed);
        fclose(log);
    }
#endif
#ifdef VR_VITA_GXM_PRESENT
    if (!vr_screen_finish_work()) result_code=4;
    if (test && (direct_differences || (direct_frames && !present_enabled))) result_code=9;
    sceClibPrintf("VR direct GXM: %u frames, %u scanout checks, %u different\n",direct_frames,direct_checks,direct_differences);
    if (FILE *log=fopen(startup_path,"a")) {
        fprintf(log,"GXM scanout frames=%u checked=%u different=%u direct polygon batches=%llu draw calls=%llu\n",
                direct_frames,direct_checks,direct_differences,(unsigned long long)machine->m_g3.handed,
                (unsigned long long)(gpu ? gpu->direct_draw_calls : 0));
        if (gpu) fprintf(log,"GXM directly drew %llu panel pictures with %llu rectangles, %llu alternate frames\n",
                         (unsigned long long)gpu->panel_frames,(unsigned long long)gpu->panel_rectangles,(unsigned long long)gpu->panel_fallbacks);
        fclose(log);
    }
    machine->set_gpu3d(nullptr);
    gpu.reset();
#endif
    rec::detach(machine->cpu());
    if(audio) SDL_DestroyAudioStream(audio);
    if (!vr_screen_acquire()) return 4;
    menu.close();
    loading_art.reset();
    vr_screen_close(window,renderer);
    stop_cabinet_workers();
    machine.reset();
    SDL_Quit();
#ifdef VR_ENHANCED_GXM
    if (paired_pkg && result_code==0 && !gpu_pass) {
        FILE *flag=fopen(VitaEnhancedTrace::next_pass,"w");
        if (!flag) return 25;
        bool saved=fprintf(flag,"%u\n",pair_id)>0;
        if (fclose(flag)!=0 || !saved) return 25;
        sceAppMgrLoadExec("app0:eboot.bin",nullptr,nullptr);
        // Older preview backends return here. Reopening resumes at the GXM pass.
    } else if (paired_pkg && result_code==0 && gpu_pass) remove(VitaEnhancedTrace::next_pass);
#endif
    return result_code;
}
