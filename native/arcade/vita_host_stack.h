#pragma once

// A Vita kernel wait must run on the thread's registered stack. Translated V60
// instructions can reach the UART from a private coroutine stack mid-slice.
namespace rec {
void on_host_stack(void (*work)(void *), void *argument);
}

#ifdef __vita__
#include <cstdint>
#include <span>
namespace rec {
// The foreground cabinet uses the low end of the kernel's main-thread stack.
void set_vita_game_stack(std::span<uint8_t> stack);
size_t vita_game_stack_used();
}
#endif
