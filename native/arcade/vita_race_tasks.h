#pragma once
#include <bit>
#include <cstdint>
#include <cstring>
#include <span>

// Advance through the arcade's object list after a car, scenery, camera or
// sound task returns. Its profiling timer is sampled twice in cabinet order.
template<class Timer,class Flags>
bool vr_next_race_task(std::span<const uint8_t> records,std::span<uint8_t> work,
                       uint32_t *reg,Flags &flags,Timer timer)
{
    static_assert(std::endian::native==std::endian::little);
    constexpr unsigned tasks=197, remaining_at=0x12fc, previous_at=0x27fc, elapsed_at=0x2800;
    const uint32_t at=reg[25]-0x400000u;
    if (uint64_t(at)+10>records.size() || work.size()<elapsed_at+4*tasks) return false;
    const auto read=[](const uint8_t *p) { uint32_t v; std::memcpy(&v,p,4); return v; };
    const auto write=[](uint8_t *p,uint32_t v) { std::memcpy(p,&v,4); };
    const uint32_t remaining=read(work.data()+remaining_at);
    if (remaining<=1 || remaining>tasks) return false;
    write(work.data()+remaining_at,remaining-1);
    reg[25]+=read(records.data()+at+6);
    reg[2]=tasks-(remaining-1);
    reg[3]=reg[2]-1;
    const uint32_t delta=timer()-read(work.data()+previous_at);
    reg[0]=delta>>3;
    flags.CY=(delta>>2)&1;
    flags.OV=flags.S=0;
    flags.Z=reg[0]==0;
    write(work.data()+elapsed_at+reg[3]*4,reg[0]);
    write(work.data()+previous_at,timer());
    return true;
}
