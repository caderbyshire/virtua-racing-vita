#pragma once
#include <array>
#include <cstdint>
#include "course.h"

// Virtua Racing's geometry requests. Arguments arrive individually and some
// commands publish a result before the game sends the last argument.
struct VRGeometryReply {
    std::array<uint32_t,12> words;
    unsigned count=0;
    struct Store { uint16_t address; uint32_t value; };
    std::array<Store,4> stores;
    unsigned written=0;
    void store(unsigned address,uint32_t value) { stores[written++]={uint16_t(address&0x1fff),value}; }
    void push(uint32_t value) { words[count++]=value; }
};

class VRRacingGeometry {
public:
    // Both immutable ROM regions are little-endian 32-bit words. The tables
    // occupy 65536 words and racing scenery occupies 524288 words.
    VRRacingGeometry(const uint32_t *tables,const uint32_t *scenery) : tables(tables),scenery(scenery) {}
    void reset();
    bool push_translated_yaw(const VRPoint &position, int16_t heading);
    bool car_corners(const VRPoint &position,int16_t heading,const std::array<VRPoint,4> &offsets,
                     std::array<VRPoint,4> &world);
    void road_contact(uint32_t height,uint32_t list,uint32_t x,uint32_t z,VRGeometryReply &out);
    uint32_t binary(unsigned operation,uint32_t left,uint32_t right);
    bool input(uint32_t value,VRGeometryReply &out);
    // State at the FIFO command boundary for cabinet diagnostics that still
    // run from their separately compiled firmware.
    void export_state(uint32_t *local,uint32_t *extended) const;
    void restore(const VRRacingGeometry &other);
    static bool implements(unsigned command);
    bool ready() const { return started && received==expected; }

private:
    const uint32_t *tables,*scenery;
    using Matrix=std::array<float,12>;
    std::array<Matrix,8> matrices{};
    unsigned depth=0,cmd=0,received=0,expected=0;
    bool started=false;
    std::array<uint32_t,12> argument{};
    unsigned track=0,destination=0;
    float accumulator=0;
    std::array<float,4> sphere{};
    std::array<float,3> circle{};
    std::array<VRPoint,4> box{};
    float dx=0,dz=0;

    void rotate(Matrix &matrix,unsigned axis,unsigned angle) const;
    float sine(unsigned angle) const;
    float invsqrt(float value) const;
    uint32_t angle(float x,float y) const;
    uint32_t course_word(unsigned offset) const { return scenery[offset&0x7ffff]; }
    VRRoadQuad quad(unsigned index) const;
    void lookup(float height,unsigned list,float x,float z,VRGeometryReply &out) const;
    uint32_t binary_result(unsigned operation,float left,float right) const;
    void execute(VRGeometryReply &out);
};
