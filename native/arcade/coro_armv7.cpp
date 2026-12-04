#include "src/rt/coro.h"
#include <cstdint>
#include <cstring>

extern "C" void vr_coro_start();
void coro_init(coro_ctx *ctx, void *stack, size_t size, void (*fn)(void *), void *arg)
{
    auto top=(reinterpret_cast<uintptr_t>(stack)+size) & ~uintptr_t(7);
    auto *frame=reinterpret_cast<uint32_t *>(top-104);
    std::memset(frame,0,104);
    asm volatile("vmrs %0, fpscr":"=r"(frame[16]));
    frame[17]=reinterpret_cast<uintptr_t>(fn);  // r4
    frame[18]=reinterpret_cast<uintptr_t>(arg); // r5
    frame[25]=reinterpret_cast<uintptr_t>(&vr_coro_start);
    ctx->sp=frame;
}
