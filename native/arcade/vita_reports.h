#pragma once
#include <SDL3/SDL_mutex.h>
#include <SDL3/SDL_thread.h>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>

struct VitaReportText {
    char bytes[2048];
    size_t size=0;
    bool valid=true;

    int print(const char *format, ...) __attribute__((format(printf,2,3))) {
        if (!valid) return -1;
        va_list args;
        va_start(args,format);
        int n=vsnprintf(bytes+size,sizeof(bytes)-size,format,args);
        va_end(args);
        if (n<0 || size_t(n)>=sizeof(bytes)-size) { valid=false; return -1; }
        size+=size_t(n);
        return n;
    }
};

// One game-thread producer. All paths passed here have static storage duration.
class VitaReports {
    struct Entry {
        const char *path, *temp;
        size_t size;
        char bytes[sizeof(VitaReportText::bytes)];
    };
    static constexpr unsigned capacity=32;
    std::unique_ptr<Entry[]> slots{new(std::nothrow) Entry[capacity]};
    SDL_Semaphore *ready=slots ? SDL_CreateSemaphore(0) : nullptr;
    std::atomic<unsigned> head{0}, tail{0};
    std::atomic<bool> stopping{false}, failed{false};
    SDL_Thread *thread=nullptr;

    static int SDLCALL run(void *context) {
        auto &q=*static_cast<VitaReports *>(context);
        SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
        for (;;) {
            SDL_WaitSemaphore(q.ready);
            const unsigned i=q.tail.load(std::memory_order_relaxed);
            if (i==q.head.load(std::memory_order_acquire)) {
                if (q.stopping.load(std::memory_order_acquire)) return 0;
                continue;
            }
            const Entry &entry=q.slots[i%capacity];
            FILE *f=fopen(entry.temp ? entry.temp : entry.path,entry.temp ? "wb" : "ab");
            bool ok=false;
            if (f) {
                ok=fwrite(entry.bytes,1,entry.size,f)==entry.size;
                if (fclose(f)!=0) ok=false;
                if (ok && entry.temp) ok=rename(entry.temp,entry.path)==0;
            }
            if (!ok) q.failed.store(true);
            q.tail.store(i+1,std::memory_order_release);
        }
    }
public:
    VitaReports() {
        if (ready) thread=SDL_CreateThread(run,"race reports",this);
    }
    bool submit(const char *path,const char *temp,const VitaReportText &text) {
        unsigned i=head.load(std::memory_order_relaxed);
        if (!thread || !text.valid || i-tail.load(std::memory_order_acquire)>=capacity) {
            failed.store(true);
            return false;
        }
        auto &entry=slots[i%capacity];
        entry.path=path;
        entry.temp=temp;
        entry.size=text.size;
        memcpy(entry.bytes,text.bytes,text.size);
        head.store(i+1,std::memory_order_release);
        SDL_SignalSemaphore(ready);
        return true;
    }
    bool finish() {
        if (thread) {
            stopping.store(true,std::memory_order_release);
            SDL_SignalSemaphore(ready);
            SDL_WaitThread(thread,nullptr);
            thread=nullptr;
        }
        if (ready) { SDL_DestroySemaphore(ready); ready=nullptr; }
        return !failed.load();
    }
    ~VitaReports() { finish(); }
};
