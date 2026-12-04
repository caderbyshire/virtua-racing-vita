#pragma once
#ifdef VR_LINK_SOUND_WAIT_TRACE
#include "vita_sound_wait_trace.h"
#endif
#include "vita_worker.h"
#if defined(__vita__) || defined(VR_TEST_HOST_STACK)
#include "vita_host_stack.h"
#endif
#include "src/machine/m1audio.h"
#include <SDL3/SDL_timer.h>
#include <array>

// Only a masked sound IRQ permits run-ahead. The main CPU flushes this queue
// before reading the UART or enabling the interrupt. Once a frame is sealed,
// the renderer may run while the worker finishes its last packet.
class VitaSoundBatch
{
public:
    struct Measurements {
        unsigned jobs = 0, threaded_lines = 0;
        bool continued = false;
        uint64_t work_ns = 0, wait_ns = 0;
    } stats;

    ~VitaSoundBatch()
    {
        end();
        if (ready_) SDL_DestroySemaphore(ready_);
    }

    void begin(m1audio &board, std::vector<int16_t> &samples, int &rx, int &delay,
               int line_cycles, int byte_cycles, double usec, bool profile)
    {
        board_ = &board;
        output_ = &samples;
        rx_ = &rx;
        delay_ = &delay;
        cycles_ = line_cycles;
        byte_cycles_ = byte_cycles;
        usec_ = usec;
        profile_ = profile;
        stats = {};
    }

    bool active() const { return board_ != nullptr; }
    unsigned worker_lines() const { return stats.threaded_lines + (running_ ? count_ : 0); }
    bool pending() const { return tail_ != Tail::none; }
    bool may_continue() const { return tail_ == Tail::open; }

    // At most one catch-up frame shares the current ordered stream. UART and
    // interrupt accesses still drain it at the exact scanline that observes it.
    bool continue_frame()
    {
        if (!may_continue()) return false;
        tail_ = Tail::none;
        stats.continued = true;
        return true;
    }

    void seal()
    {
        if (may_continue()) {
            publish(true);
            tail_ = Tail::sealed;
        }
    }

    void finish_frame(bool overlap, bool allow_catchup = false)
    {
        if (overlap && running_) {
            tail_ = Tail::open;
            if (!allow_catchup || stats.continued) seal();
        } else end();
    }

    void queue(int command)
    {
        Packet &packet = packets_[next_];
        packet.commands[count_++] = command;
        if (count_ != packet.commands.size()) return;
        if (next_ + 1 == packets_.size()) {
            sync();
            return;
        }
        if (!running_) {
            prepare();
            if (!tried_) {
                tried_ = true;
                ready_ = SDL_CreateSemaphore(0);
            }
            running_ = ready_ && worker_.start(*this);
            if (!running_) {
                run(packet, count_);
                count_ = 0;
                commit();
                return;
            }
        }
        publish(false);
    }

    void sync()
    {
        if (!count_ && !running_) return;
#if defined(__vita__) || defined(VR_TEST_HOST_STACK)
        rec::on_host_stack([](void *context) {
            static_cast<VitaSoundBatch *>(context)->drain();
        }, this);
#else
        drain();
#endif
    }

    void end()
    {
        sync();
        board_ = nullptr;
    }

    void operator()()
    {
        for (const Packet &packet : packets_) {
            SDL_WaitSemaphore(ready_);
#ifdef VR_LINK_SOUND_WAIT_TRACE
            if (&packet==packets_.data()) vr_sound_trace_worker(true);
#endif
            const uint64_t start = profile_ ? SDL_GetTicksNS() : 0;
            run(packet, packet.length);
            if (profile_) work_ns_ += SDL_GetTicksNS() - start;
            if (packet.last) {
#ifdef VR_LINK_SOUND_WAIT_TRACE
                vr_sound_trace_worker(false);
#endif
                break;
            }
        }
    }

private:
    // Each published packet belongs to the consumer until the next UART or
    // frame barrier. A slow sound board never forces a mid-frame join just
    // because another packet is ready.
    struct Packet {
        std::array<int16_t, 32> commands;
        unsigned length;
        bool last;
    };

    void run(const Packet &packet, unsigned length)
    {
        for (unsigned i = 0; i < length; ++i) {
            if (packet.commands[i] >= 0) board_->rx_byte(uint8_t(packet.commands[i]));
            if (delay_value_ > 0) delay_value_ -= cycles_;
            if (rx_value_ < 0 && delay_value_ <= 0 && board_->tx_pending()) {
                rx_value_ = board_->tx_byte();
                delay_value_ = byte_cycles_;
            }
            board_->run(usec_, samples_);
        }
    }

    void prepare()
    {
        rx_value_ = *rx_;
        delay_value_ = *delay_;
        samples_.clear();
        work_ns_ = 0;
    }

    void publish(bool last)
    {
        Packet &packet = packets_[next_++];
        packet.length = count_;
        packet.last = last;
        if (count_) ++stats.jobs;
        stats.threaded_lines += count_;
        count_ = 0;
        SDL_SignalSemaphore(ready_);
    }

    void drain()
    {
        if (running_) {
            if (tail_ != Tail::sealed) publish(true);
            const uint64_t start = profile_ ? SDL_GetTicksNS() : 0;
#ifdef VR_LINK_SOUND_WAIT_TRACE
            const uint64_t join_start=vr_sound_trace_clock();
#endif
            worker_.wait();
#ifdef VR_LINK_SOUND_WAIT_TRACE
            vr_sound_trace_join(join_start,vr_sound_trace_clock());
#endif
            if (profile_) {
                stats.wait_ns += SDL_GetTicksNS() - start;
                stats.work_ns += work_ns_;
            }
            running_ = false;
            tail_ = Tail::none;
        } else {
            prepare();
            run(packets_[0], count_);
            count_ = 0;
        }
        next_ = 0;
#ifdef VR_LINK_SOUND_WAIT_TRACE
        const uint64_t commit_start=vr_sound_trace_clock();
#endif
        commit();
#ifdef VR_LINK_SOUND_WAIT_TRACE
        vr_sound_trace_commit(commit_start);
#endif
    }

    void commit()
    {
        *rx_ = rx_value_;
        *delay_ = delay_value_;
        output_->insert(output_->end(), samples_.begin(), samples_.end());
    }

    VitaWorker worker_{"Arcade sound"};
    m1audio *board_ = nullptr;
    std::vector<int16_t> *output_ = nullptr, samples_;
    int *rx_ = nullptr, *delay_ = nullptr;
    int rx_value_ = -1, delay_value_ = 0, cycles_ = 0, byte_cycles_ = 0;
    double usec_ = 0;
    SDL_Semaphore *ready_ = nullptr;
    // Two 424-scanline cabinet frames fit without reusing a live packet.
    std::array<Packet, 28> packets_;
    unsigned count_ = 0, next_ = 0;
    bool tried_ = false;
    enum class Tail { none, open, sealed };
    Tail tail_ = Tail::none;
    bool running_ = false, profile_ = false;
    uint64_t work_ns_ = 0;
};
