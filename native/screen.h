#ifndef VR_SCREEN_H
#define VR_SCREEN_H
#include <SDL3/SDL.h>
#ifdef __vita__
#include "pacing.h"
extern VRPacing vr_display_pacing;
extern VRPacing vr_prerace_pacing;
typedef struct { uint32_t serial,refresh; } VRDisplayLatch;
VRDisplayLatch vr_screen_last_latch(void);
bool vr_screen_acquire(void);
/* Set a single game picture's earliest submission refresh after acquire. */
void vr_screen_schedule_refresh(uint32_t refresh);
uint64_t vr_screen_last_scale_ns(void);
void *vr_screen_native_back(void);
bool vr_screen_finish_work(void);
bool vr_screen_queue_native(bool (*render)(void *), void *context, bool show_fps);
bool vr_screen_owns_buffer(const void *address);
void vr_screen_tone(int brightness,int gamma);
bool vr_screen_arcade(const uint32_t *pixels, int width, int height, bool wide, bool fit, bool show_fps);
bool vr_screen_check_arcade(const uint32_t *pixels, int width, int height, bool wide, bool fit, bool show_fps, bool exhaustive);
bool vr_screen_submit(SDL_Renderer *renderer);
#endif
bool vr_screen_open(SDL_Window **window, SDL_Renderer **renderer);
bool vr_screen_present(SDL_Renderer *renderer);
void vr_screen_close(SDL_Window *window, SDL_Renderer *renderer);
#endif
