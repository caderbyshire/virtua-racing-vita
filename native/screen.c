#include "screen.h"
#ifdef __vita__
#include <psp2/display.h>
#include <string.h>
#include <math.h>
#include <arm_neon.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

enum { WIDTH=960, HEIGHT=544 };
static SDL_Surface *surface;
static int back;
static bool pending;
static uint64_t last_scale_ns;
static SceUID blocks[2]={-1,-1};
static bool display_used;
// Some display providers retain the submitted address after successful blanking.
// This black surface remains mapped until the process and its display are gone.
static uint32_t blank_pixels[480*272] __attribute__((aligned(4096)));
static SceDisplayFrameBuf buffers[2];
VRPacing vr_display_pacing;
VRPacing vr_prerace_pacing;
static VRDisplayLatch latest_latch;
VRDisplayLatch vr_screen_last_latch(void) { return latest_latch; }

#ifdef VR_LAN_FRAME_PROFILE
static uint64_t profile_latch_ns;
static uint32_t profile_serial;
uint64_t vr_link_profile_latch_time(uint32_t *serial) { *serial=profile_serial; return profile_latch_ns; }
#endif

static bool measuring_latches(void)
{
#ifdef VR_LINK_SOUND_AB
    extern bool vr_link_sound_tracing(void);
    if (vr_link_sound_tracing()) return true;
#endif
    return vr_display_pacing.active || vr_prerace_pacing.active;
}

static void record_latch_at(uint32_t refresh, uint64_t now, bool latched)
{
#ifdef VR_LAN_FRAME_PROFILE
    profile_latch_ns=latched ? now : 0;
    profile_serial=latest_latch.serial;
#endif
    vr_pacing_sample(&vr_display_pacing,refresh,now,latched);
    vr_pacing_sample(&vr_prerace_pacing,refresh,now,latched);
}

/* The main thread sets the target with the back buffer acquired. The display
   worker returns the observed latch with ownership of that buffer. */
static bool paced_submit, paced_latched;
static uint32_t submit_after, paced_refresh;
static uint64_t paced_time;

void vr_screen_schedule_refresh(uint32_t refresh)
{
    submit_after=refresh;
    paced_submit=true;
}

/* Only one submitted picture may be in flight. The producer owns the
   staging buffer and back index again after it observes the done semaphore. */
enum { ARCADE_WIDTH=496, ARCADE_HEIGHT=384 };
static struct {
    SDL_Thread *thread;
    SDL_Semaphore *ready, *done;
    uint32_t *pixels;
    bool (*render)(void *);
    void *context;
    bool started, busy, stop, submitted, wide, fit, fps;
} scanout;

#ifdef VR_ENHANCED_GXM
bool vr_bench_wait_timing;
uint64_t vr_bench_display_wait_ns;
#endif
bool vr_screen_finish_work(void)
{
    if (!scanout.busy) return true;
#ifdef VR_ENHANCED_GXM
    uint64_t begin=vr_bench_wait_timing ? SDL_GetTicksNS() : 0;
#endif
    SDL_WaitSemaphore(scanout.done);
#ifdef VR_ENHANCED_GXM
    if (begin) vr_bench_display_wait_ns+=SDL_GetTicksNS()-begin;
#endif
    scanout.busy=false;
    pending=scanout.submitted;
    return pending;
}

bool vr_screen_owns_buffer(const void *address)
{
    return address && (address==buffers[0].base || address==buffers[1].base);
}

static void release_display_blocks(const void *front)
{
    for (int i=0;i<2;++i) {
        if (blocks[i]>=0 && (!front || front!=buffers[i].base) && sceKernelFreeMemBlock(blocks[i])>=0) {
            blocks[i]=-1;
            buffers[i]=(SceDisplayFrameBuf){0};
        }
    }
}

static bool detach_display(void)
{
    SceDisplayFrameBuf front={.size=sizeof(front)};
    if (display_used) {
        int rc=sceDisplaySetFrameBuf(NULL,SCE_DISPLAY_SETBUF_IMMEDIATE);
        if (rc<0 || sceDisplayGetFrameBuf(&front,SCE_DISPLAY_SETBUF_IMMEDIATE)<0 ||
            vr_screen_owns_buffer(front.base)) {
            const SceDisplayFrameBuf blank={sizeof(blank),blank_pixels,480,SCE_DISPLAY_PIXELFORMAT_A8B8G8R8,480,272};
            if (sceDisplaySetFrameBuf(&blank,SCE_DISPLAY_SETBUF_NEXTFRAME)<0 ||
                sceDisplayWaitSetFrameBuf()<0 ||
                sceDisplayGetFrameBuf(&front,SCE_DISPLAY_SETBUF_IMMEDIATE)<0) return false;
        }
        if (vr_screen_owns_buffer(front.base)) return false;
        if (sceDisplayWaitVblankStart()<0) return false;
        display_used=false;
    }
    release_display_blocks(front.base);
    return blocks[0]<0 && blocks[1]<0;
}

static int submit_display(void)
{
    const bool paced=paced_submit;
    paced_submit=false;
    uint32_t before=0;
    if (paced) {
        while ((int32_t)((before=(uint32_t)sceDisplayGetVcount())-submit_after)<0)
            if (sceDisplayWaitVblankStart()<0) return -1;
    }
    const int result=sceDisplaySetFrameBuf(&buffers[back],SCE_DISPLAY_SETBUF_NEXTFRAME);
    if (result==0) display_used=true;
    if (paced && result==0) {
        if (sceDisplayWaitSetFrameBuf()<0) return -1;
        if ((uint32_t)sceDisplayGetVcount()==before && sceDisplayWaitVblankStart()<0) return -1;
        paced_refresh=(uint32_t)sceDisplayGetVcount();
        paced_time=SDL_GetTicksNS();
        paced_latched=true;
    }
    return result;
}

bool vr_screen_open(SDL_Window **window, SDL_Renderer **renderer)
{
    *window=NULL;
    *renderer=NULL;
    if (surface || !detach_display() || !SDL_Init(SDL_INIT_GAMEPAD|SDL_INIT_EVENTS)) return false;
    back=0;
    pending=false;
    paced_submit=paced_latched=false;
    latest_latch=(VRDisplayLatch){0};
    for (int i=0;i<2;i++) {
        const size_t size=(WIDTH*HEIGHT*4+0x3ffff) & ~(size_t)0x3ffff;
        blocks[i]=sceKernelAllocMemBlock("VR display",SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,size,NULL);
        void *mem=NULL;
        if (blocks[i]<0 || sceKernelGetMemBlockBase(blocks[i],&mem)<0) goto fail;
        buffers[i]=(SceDisplayFrameBuf){sizeof(SceDisplayFrameBuf),mem,WIDTH,
            SCE_DISPLAY_PIXELFORMAT_A8B8G8R8,WIDTH,HEIGHT};
    }
    surface=SDL_CreateSurfaceFrom(WIDTH,HEIGHT,SDL_PIXELFORMAT_ABGR8888,buffers[0].base,WIDTH*4);
    if (surface && (*renderer=SDL_CreateSoftwareRenderer(surface))) return true;
fail:
    SDL_DestroySurface(surface);
    surface=NULL;
    release_display_blocks(NULL);
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD|SDL_INIT_EVENTS);
    return false;
}
/* The arcade CPU and DSP can run while the previous picture waits for vblank.
   Acquire the other buffer only after the display has latched the submitted one. */
bool vr_screen_acquire(void)
{
    if (!vr_screen_finish_work()) return false;
    if (!pending) return true;
#ifdef VR_ENHANCED_GXM
    uint64_t wait_start=vr_bench_wait_timing ? SDL_GetTicksNS() : 0;
#endif
    SceDisplayFrameBuf front={.size=sizeof(front)};
    if (sceDisplayGetFrameBuf(&front,SCE_DISPLAY_SETBUF_IMMEDIATE)<0) return false;
    if (front.base!=buffers[back].base && sceDisplayWaitSetFrameBuf()<0) return false;
    uint32_t refresh=paced_latched ? paced_refresh : (uint32_t)sceDisplayGetVcount();
    // Some implementations make the new address observable before the next
    // scan starts. Submit at most one distinct picture per physical refresh.
    if (latest_latch.serial && refresh==latest_latch.refresh) {
        if (sceDisplayWaitVblankStart()<0) return false;
        refresh=(uint32_t)sceDisplayGetVcount();
    }
#ifdef VR_ENHANCED_GXM
    if (wait_start) vr_bench_display_wait_ns+=SDL_GetTicksNS()-wait_start;
#endif
    ++latest_latch.serial;
    latest_latch.refresh=refresh;
    if (measuring_latches()) {
        if (sceDisplayGetFrameBuf(&front,SCE_DISPLAY_SETBUF_IMMEDIATE)<0) return false;
        record_latch_at(refresh,paced_latched ? paced_time : SDL_GetTicksNS(),front.base==buffers[back].base);
    }
    paced_latched=false;
    back^=1;
    surface->pixels=buffers[back].base;
    pending=false;
    return true;
}

static uint8_t tones[256];
static bool tone_enabled;
void vr_screen_tone(int brightness,int gamma)
{
    vr_screen_finish_work();
    tone_enabled=brightness!=100 || gamma!=100;
    if (!tone_enabled) return;
    for (int i=0;i<256;i++) {
        float level=powf(i/255.0f,100.0f/gamma)*brightness/100.0f;
        tones[i]=(uint8_t)lroundf(fminf(level,1)*255);
    }
}

static inline void double_pixels(const uint32_t *source,uint32_t *dest)
{
    uint8x16_t rev=vrev32q_u8(vreinterpretq_u8_u32(vld1q_u32(source)));
    uint32x4_t rgb=vorrq_u32(vshrq_n_u32(vreinterpretq_u32_u8(rev),8),vdupq_n_u32(0xff000000));
    uint32x4x2_t pair={{rgb,rgb}};
    vst2q_u32(dest,pair);
}

static void wide_arcade_row(const uint32_t *src,uint32_t *dest)
{
    // 496 -> 960 repeats every 31 source pixels. Only pixels 7 and 23
    // occur once. The next store overwrites their second copy.
    for (int block=0;block<16;block++,src+=31,dest+=60) {
        double_pixels(src,dest);       double_pixels(src+4,dest+8);
        double_pixels(src+8,dest+15);  double_pixels(src+12,dest+23);
        double_pixels(src+16,dest+31); double_pixels(src+20,dest+39);
        double_pixels(src+24,dest+46); double_pixels(src+27,dest+52);
    }
}

static bool fps_counter(uint32_t *dest, int pitch)
{
    static const unsigned char digits[10][5]={{7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},
        {5,5,7,1,1},{7,4,7,1,7},{7,4,7,5,7},{7,1,1,1,1},{7,5,7,5,7},{7,5,7,1,7}};
    static uint64_t start,last;
    static unsigned count,rate;
    const uint64_t now=SDL_GetTicksNS();
    if (!start || now-last>500000000) {
        start=now;
        count=rate=0;
    } else {
        ++count;
        const uint64_t elapsed=now-start;
        if (elapsed>=750000000) {
            rate=(unsigned)((count*1000000000ull+elapsed/2)/elapsed);
            start=now;
            count=0;
        }
    }
    last=now;
    if (!rate) return false;
    if (rate>99) rate=99;
    for (int y=0;y<14;y++) for (int x=0;x<24;x++) {
        int px=x-3,py=y-2;
        unsigned n=x<12 ? rate/10 : rate%10;
        if(x>=12)px-=10;
        bool ink=px>=0 && px<6 && py>=0 && py<10 && (digits[n][py/2] & (4>>(px/2)));
        dest[y*pitch+x]=ink?0xff40d8ff:0xff231710;
    }
    return true;
}

void *vr_screen_native_back(void)
{
    return vr_screen_acquire() ? buffers[back].base : NULL;
}

static bool submit_native(bool show_fps)
{
    if (show_fps) fps_counter((uint32_t *)buffers[back].base+4*WIDTH+WIDTH-28,WIDTH);
    return submit_display()==0;
}

/* Convert the cabinet picture directly into scanout memory. Scaling a row in
   cached RAM avoids reading CDRAM when a source row covers two display lines. */
static bool scale_and_submit(const uint32_t *pixels, int width, int height, bool wide, bool fit, bool show_fps)
{
    static int source_x[WIDTH], cached_width, cached_columns;
    const uint64_t start=SDL_GetTicksNS();
    const int columns=wide ? WIDTH : 726, rows=wide && !fit ? 540 : HEIGHT;
    const int left=(WIDTH-columns)/2, top=(HEIGHT-rows)/2;
    if (cached_width!=width || cached_columns!=columns) {
        for (int x=0;x<columns;x++) source_x[x]=(2*x+1)*width/(2*columns);
        cached_width=width;
        cached_columns=columns;
    }
    uint32_t *dest=buffers[back].base;
    uint32_t line[WIDTH]={0};
    int previous=-1;
    if (top) memset(dest,0,(size_t)top*WIDTH*4);
    for (int y=0;y<rows;y++) {
        const int sy=(2*y+1)*height/(2*rows);
        if (sy!=previous) {
            const uint32_t *src=pixels+sy*width;
            if (wide && width==496 && !tone_enabled) wide_arcade_row(src,line);
            else for (int x=0;x<columns;x++) {
                const uint32_t rgb=src[source_x[x]];
                if (tone_enabled) {
                    line[left+x]=0xff000000u|((uint32_t)tones[rgb&255]<<16)|((uint32_t)tones[(rgb>>8)&255]<<8)|tones[(rgb>>16)&255];
                    continue;
                }
                line[left+x]=0xff000000u|((rgb&0xffu)<<16)|(rgb&0xff00u)|((rgb>>16)&0xffu);
            }
            previous=sy;
        }
        memcpy(dest+(y+top)*WIDTH,line,sizeof(line));
    }
    if (top) memset(dest+(top+rows)*WIDTH,0,(size_t)top*WIDTH*4);
    if (show_fps) fps_counter(dest+4*WIDTH+WIDTH-28,WIDTH);
    last_scale_ns=SDL_GetTicksNS()-start;
    return submit_display()==0;
}

/* Read after acquire has joined the most recent CPU scanout job. */
uint64_t vr_screen_last_scale_ns(void) { return last_scale_ns; }

static int SDLCALL scanout_thread(void *unused)
{
    (void)unused;
    for (;;) {
        SDL_WaitSemaphore(scanout.ready);
        if (scanout.stop) return 0;
        if (scanout.render)
            scanout.submitted=scanout.render(scanout.context) && submit_native(scanout.fps);
        else
            scanout.submitted=scale_and_submit(scanout.pixels,ARCADE_WIDTH,ARCADE_HEIGHT,
                                               scanout.wide,scanout.fit,scanout.fps);
        SDL_SignalSemaphore(scanout.done);
    }
}

static void open_scanout(void)
{
    scanout.started=true;
    scanout.pixels=SDL_malloc(ARCADE_WIDTH*ARCADE_HEIGHT*sizeof(*scanout.pixels));
    scanout.ready=SDL_CreateSemaphore(0);
    scanout.done=SDL_CreateSemaphore(0);
    if (scanout.pixels && scanout.ready && scanout.done)
        scanout.thread=SDL_CreateThread(scanout_thread,"Arcade display",NULL);
}

/* The producer already owns the back buffer. The renderer keeps its command
   buffers alive until the next vr_screen_finish_work() or acquire(). */
bool vr_screen_queue_native(bool (*render)(void *), void *context, bool show_fps)
{
    if (!scanout.started) open_scanout();
    if (!scanout.thread) {
        pending=render(context) && submit_native(show_fps);
        return pending;
    }
    scanout.render=render;
    scanout.context=context;
    scanout.fps=show_fps;
    scanout.busy=true;
    SDL_SignalSemaphore(scanout.ready);
    return true;
}

bool vr_screen_arcade(const uint32_t *pixels, int width, int height, bool wide, bool fit, bool show_fps)
{
    if (!pixels || width<=0 || height<=0 || !vr_screen_acquire()) return false;
    if (width==ARCADE_WIDTH && height==ARCADE_HEIGHT) {
        if (!scanout.started) open_scanout();
        if (scanout.thread) {
            scanout.render=NULL;
            memcpy(scanout.pixels,pixels,ARCADE_WIDTH*ARCADE_HEIGHT*sizeof(*pixels));
            scanout.wide=wide;
            scanout.fit=fit;
            scanout.fps=show_fps;
            scanout.busy=true;
            SDL_SignalSemaphore(scanout.ready);
            return true;
        }
    }
    pending=scale_and_submit(pixels,width,height,wide,fit,show_fps);
    return pending;
}

/* Read the latched display buffer. Test runs check every pixel. Physical
   play samples rows on a few frames to bound the diagnostic cost. */
bool vr_screen_check_arcade(const uint32_t *pixels, int width, int height, bool wide, bool fit, bool show_fps, bool exhaustive)
{
    SceDisplayFrameBuf front={.size=sizeof(front)};
    if (!vr_screen_acquire() || sceDisplayGetFrameBuf(&front,SCE_DISPLAY_SETBUF_IMMEDIATE)<0 ||
        !vr_screen_owns_buffer(front.base) || front.pixelformat!=SCE_DISPLAY_PIXELFORMAT_A8B8G8R8 ||
        front.width!=WIDTH || front.height!=HEIGHT || front.pitch<WIDTH) return false;
    const int columns=wide ? WIDTH : 726, rows=wide && !fit ? 540 : HEIGHT;
    const int left=(WIDTH-columns)/2, top=(HEIGHT-rows)/2;
    const uint32_t *actual=front.base;
    for (int y=0;y<HEIGHT;y+=exhaustive ? 1 : 17) for (int x=0;x<WIDTH;x++) {
        if (show_fps && y>=4 && y<18 && x>=WIDTH-28 && x<WIDTH-4) continue;
        const uint32_t got=actual[y*front.pitch+x];
        if (y<top || y>=top+rows || x<left || x>=left+columns) {
            if (got&0x00ffffffu) return false;
            continue;
        }
        const int sy=(2*(y-top)+1)*height/(2*rows), sx=(2*(x-left)+1)*width/(2*columns);
        const uint32_t rgb=pixels[sy*width+sx];
        uint8_t r=rgb>>16, g=rgb>>8, b=rgb;
        if (tone_enabled) { r=tones[r]; g=tones[g]; b=tones[b]; }
        const uint32_t expected=0xff000000u|((uint32_t)b<<16)|((uint32_t)g<<8)|r;
        if (got!=expected) {
            sceClibPrintf("VR scanout mismatch screen %d,%d cabinet %d,%d expected %08x actual %08x\n",
                x,y,sx,sy,expected,got);
            return false;
        }
    }
    return true;
}

bool vr_screen_submit(SDL_Renderer *renderer)
{
    if (pending || !SDL_FlushRenderer(renderer)) return false;
    pending=submit_display()==0;
    return pending;
}

bool vr_screen_present(SDL_Renderer *renderer)
{
    bool flushed=SDL_FlushRenderer(renderer);
    int status=submit_display();
    static bool reported;
    if (!reported) {
        sceClibPrintf("VR first framebuffer submission: %08x\n",(unsigned)status);
        reported=true;
    }
    int waited=sceDisplayWaitVblankStart();
    if (measuring_latches()) {
        SceDisplayFrameBuf current={.size=sizeof(current)};
        bool latched=sceDisplayGetFrameBuf(&current,SCE_DISPLAY_SETBUF_IMMEDIATE)==0
            && current.base==buffers[back].base;
        record_latch_at((uint32_t)sceDisplayGetVcount(),SDL_GetTicksNS(),flushed && status==0 && waited==0 && latched);
    }
    if (!flushed || status<0 || waited<0) {
        SDL_Event quit={.type=SDL_EVENT_QUIT};
        SDL_PushEvent(&quit);
        return false;
    }
    /* SDL has flushed all commands and the display now scans the submitted
       buffer. The next frame can be drawn directly in the other CDRAM block. */
    back^=1;
    surface->pixels=buffers[back].base;
    return true;
}
void vr_screen_close(SDL_Window *window,SDL_Renderer *renderer)
{
    (void)window;
    vr_screen_finish_work();
    if (scanout.thread) {
        scanout.stop=true;
        SDL_SignalSemaphore(scanout.ready);
        SDL_WaitThread(scanout.thread,NULL);
    }
    SDL_DestroySemaphore(scanout.ready);
    SDL_DestroySemaphore(scanout.done);
    SDL_free(scanout.pixels);
    memset(&scanout,0,sizeof(scanout));
    if (pending) sceDisplayWaitSetFrameBuf();
    pending=false;
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    surface=NULL;
    detach_display();
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD|SDL_INIT_EVENTS);
}
#else
bool vr_screen_open(SDL_Window **window,SDL_Renderer **renderer)
{
    if (!SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMEPAD)) return false;
    *window=SDL_CreateWindow("Virtua Racing | Native preview",960,544,0);
    if (!*window) return false;
    *renderer=SDL_CreateRenderer(*window,NULL);
    if (!*renderer) return false;
    SDL_SetRenderVSync(*renderer,1);
    SDL_SetRenderLogicalPresentation(*renderer,960,544,SDL_LOGICAL_PRESENTATION_LETTERBOX);
    return true;
}
bool vr_screen_present(SDL_Renderer *renderer) { return SDL_RenderPresent(renderer); }
void vr_screen_close(SDL_Window *window,SDL_Renderer *renderer) { SDL_DestroyRenderer(renderer); SDL_DestroyWindow(window); }
#endif
