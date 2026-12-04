#pragma once
#include <bit>
#include <cstdint>

// Approach the waypoint heading and road bank using the previous orientation.
// Angles wrap at 16 bits. On division overflow or zero the board keeps the delta.
template<class Bus>
bool vr_follow_road(Bus &bus,uint32_t *reg)
{
    const unsigned car=reg[25],road=reg[20];
    if (car-0x400000u>0x10000-0x38 ||
        !(road-0x400000u<=0x10000-14 || road-0x500000u<=0x40000-14 || road-0xf80000u<=0x80000-14)) return false;
    const int16_t divisor=std::bit_cast<int16_t>(uint16_t(reg[21]));
    const auto step=[divisor](uint16_t target,uint16_t current) {
        const auto diff=std::bit_cast<int16_t>(uint16_t(target-current));
        return uint16_t(divisor && !(diff==INT16_MIN && divisor==-1) ? diff/divisor : diff);
    };
    const auto low=[](uint32_t previous,uint16_t value){return (previous&0xffff0000u)|value;};

    const uint16_t heading=bus.read_word_unaligned(car+0x36);
    const uint16_t turn=step(uint16_t(reg[4]),heading);
    reg[4]=low(reg[4],turn);
    bus.write_word_unaligned(car+0x36,uint16_t(heading+turn));
    bus.write_word_unaligned(car+0x2c,uint16_t(heading+turn));

    const uint16_t pitch=bus.read_word_unaligned(car+0x2a);
    const uint16_t pitch_step=step(bus.read_word_unaligned(road+8),pitch);
    bus.write_word_unaligned(car+0x2a,uint16_t(pitch+pitch_step));
    const uint16_t roll=bus.read_word_unaligned(car+0x2e);
    reg[1]=low(reg[1],roll);
    reg[2]=low(reg[2],step(bus.read_word_unaligned(road+12),roll));
    // The final ADD writes roll and materializes the condition codes.
    return true;
}
