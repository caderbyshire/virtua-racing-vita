#pragma once
#include <SDL3/SDL_mutex.h>
#include <SDL3/SDL_thread.h>

// The caller keeps the job and its inputs alive until wait() returns.
class VitaWorker
{
public:
    explicit VitaWorker(const char *name) : name_(name) {}
    VitaWorker(const VitaWorker &) = delete;
    VitaWorker &operator=(const VitaWorker &) = delete;

    template<class Job> bool start(Job &job)
    {
        if (!tried_) {
            tried_ = true;
            ready_ = SDL_CreateSemaphore(0);
            done_ = SDL_CreateSemaphore(0);
            if (ready_ && done_) thread_ = SDL_CreateThread(run, name_, this);
        }
        if (!thread_) return false;
        context_ = &job;
        execute_ = [](void *context) { (*static_cast<Job *>(context))(); };
        SDL_SignalSemaphore(ready_);
        return true;
    }

    bool try_wait() { return SDL_TryWaitSemaphore(done_); }

    void wait() { SDL_WaitSemaphore(done_); }

    ~VitaWorker() { stop(); }

    void stop()
    {
        if (thread_) {
            execute_ = nullptr;
            SDL_SignalSemaphore(ready_);
            SDL_WaitThread(thread_, nullptr);
            thread_=nullptr;
        }
        if (done_) { SDL_DestroySemaphore(done_); done_=nullptr; }
        if (ready_) { SDL_DestroySemaphore(ready_); ready_=nullptr; }
    }

private:
    static int SDLCALL run(void *context)
    {
        auto &worker = *static_cast<VitaWorker *>(context);
        for (;;) {
            SDL_WaitSemaphore(worker.ready_);
            if (!worker.execute_) return 0;
            worker.execute_(worker.context_);
            SDL_SignalSemaphore(worker.done_);
        }
    }

    const char *name_;
    bool tried_ = false;
    SDL_Thread *thread_ = nullptr;
    SDL_Semaphore *ready_ = nullptr, *done_ = nullptr;
    void (*execute_)(void *) = nullptr;
    void *context_ = nullptr;
};
