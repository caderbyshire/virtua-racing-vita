#pragma once
extern "C" {
#include "controls.h"
}
#include <cstdint>

// FE6776 up to FE688F. The four remaining instructions publish the last
// pedal edge and set the condition codes read by the calling program.
template<class Bus>
int vr_race_inputs(Bus &bus,uint32_t *reg)
{
    const uint8_t wheel=bus.read_byte(0x501010);
    const uint8_t throttle=bus.read_byte(0x501014);
    const uint8_t brake=bus.read_byte(0x501018);
    VRControls state{};
    state.wheel=int32_t(bus.read_dword_unaligned(0x501060));
    state.accelerator=int32_t(bus.read_dword_unaligned(0x501064));
    state.brake=int32_t(bus.read_dword_unaligned(0x501068));
    vr_read_controls(&state,wheel,throttle,brake);
    bus.write_dword_unaligned(0x50106c,state.previous_wheel);
    bus.write_dword_unaligned(0x501060,state.wheel);
    bus.write_dword_unaligned(0x501070,state.previous_accelerator);
    bus.write_dword_unaligned(0x501064,state.accelerator);
    bus.write_dword_unaligned(0x501078,state.accelerator_pressed);
    bus.write_dword_unaligned(0x501074,state.previous_brake);
    bus.write_dword_unaligned(0x501068,state.brake);

    const int delta=int(wheel)-128;
    const int magnitude=delta<0 ? -delta : delta;
    reg[0]=state.brake;
    reg[1]=5;
    reg[2]=magnitude<5 ? 80 : 75;
    reg[3]=uint32_t(delta);
    const int wheel_steps=12+(delta<0)+(magnitude<5 ? 2 : 5+(magnitude>=80)+(delta<0));
    return wheel_steps+14+(throttle<56)+10+(brake<56);
}
