#pragma once
#include <cstdint>

class model1;
// Called by the foreground cabinet only. Each block starts at a board tick.
bool vr_link_sound_next(unsigned phase);
void vr_link_sound_board(uint64_t ns, unsigned worker_lines);
void vr_link_sound_wait(uint64_t ns);
void vr_link_sound_present(uint64_t draw_ns);
void vr_link_sound_reset();
#ifdef VR_LINK_SOUND_CATCHUP_AB
void vr_link_sound_continued(bool continued);
void vr_link_sound_skipped();
#endif
#ifdef VR_LINK_SOUND_ORACLE
#ifdef VR_LINK_SOUND_CONTINUATION
void vr_sound_tape_submit(model1 &machine);
#endif
void vr_sound_tape_start(model1 &machine);
void vr_sound_tape_read(int reply);
void vr_sound_tape_line(int command);
void vr_sound_tape_pcm(model1 &machine,unsigned phase);
bool vr_sound_tape_check(model1 &machine);
#endif
