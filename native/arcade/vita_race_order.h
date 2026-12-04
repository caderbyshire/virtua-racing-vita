#pragma once
#include <bit>
#include <cstdint>
#include <cstring>
#include <span>

// Insert one competitor into the arcade's ranking array at 503080. Progress
// sorts descending. Ties use the signed previous rank, then the original order.
inline int vr_rank_car(std::span<const uint8_t> cars,std::span<uint8_t> work,
                       uint32_t *reg,int cycles)
{
    constexpr unsigned list=0x3080, base=0x400000;
    static_assert(std::endian::native==std::endian::little);
    const unsigned count=reg[3]+1;
    if (reg[10]!=0x503080 || !count || count>32 || work.size()<list+4*(count+1) || cycles<=10*8)
        return 0;
    const auto valid=[&](uint32_t address) { return uint64_t(address-base)+0x124<=cars.size(); };
    const auto progress=[&](uint32_t address) {
        int16_t result;
        std::memcpy(&result,cars.data()+(address-base)+0xa6,sizeof(result));
        return result;
    };
    const auto rank=[&](uint32_t address) { return std::bit_cast<int8_t>(cars[address-base+0x123]); };
    if (!valid(reg[19])) return 0;
    const int16_t current=progress(reg[19]);
    const int8_t previous_rank=rank(reg[19]);
    unsigned slot=0;
    int steps=7;
    for (;slot<count;++slot) {
        uint32_t car;
        std::memcpy(&car,work.data()+list+slot*4,sizeof(car));
        if (!valid(car)) return 0;
        const int16_t other=progress(car);
        steps+=2;
        if (other<current) break;
        ++steps;
        if (other==current) {
            steps+=2;
            if (rank(car)>previous_rank) break;
        }
        steps+=2;
    }
    const unsigned shifts=count-slot;
    steps+=shifts ? 2*shifts : 1;
    // The subsequent store and ADD regenerate all condition codes before an IRQ.
    if (cycles<=(steps+2)*8) return 0;
    auto *entry=work.data()+list+slot*4;
    std::memmove(entry+4,entry,4*shifts);
    reg[0]=(reg[0]&0xffff0000u)|uint16_t(current);
    reg[1]=0;
    reg[3]=count;
    reg[11]=reg[12]=reg[10]+4*slot;
    return steps;
}
