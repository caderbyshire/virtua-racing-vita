#pragma once
#include <cstdint>

// Main-thread wait sites. The worker only writes its own core observations.
enum class SoundWaitSite { other, uart_status, uart_read, irq_mask, next_loop };
void vr_sound_trace_reset();
void vr_sound_trace_begin(unsigned phase, uint64_t tick);
void vr_sound_trace_sealed(unsigned worker_lines);
void vr_sound_trace_picture();
void vr_sound_trace_worker(bool first);
uint64_t vr_sound_trace_clock();
void vr_sound_trace_join(uint64_t start, uint64_t end);
void vr_sound_trace_commit(uint64_t start);
void vr_sound_trace_tail(bool begin);

class SoundWaitScope {
public:
    explicit SoundWaitScope(SoundWaitSite site);
    ~SoundWaitScope();
private:
    SoundWaitSite previous_;
};
