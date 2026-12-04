#include "racing_geometry.h"
#include "geometry_math.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace {
constexpr int arguments(unsigned command)
{
    switch (command) {
    case 0x19: case 0x05: case 0x06: case 0x08: case 0x10: case 0x11: case 0x20: case 0x21: case 0x25:
        return 0;
    case 0x0d: case 0x14: case 0x15: case 0x16: case 0x18: case 0x1b: case 0x1c:
    case 0x22: case 0x23: case 0x24: case 0x26: case 0x27: case 0x28: case 0x29:
    case 0x2c: case 0x2d: case 0x30:
        return 1;
    case 0x00: case 0x01: case 0x02: case 0x03: case 0x04: case 0x0a:
    case 0x1d: case 0x1e: case 0x41: case 0x42: case 0x44:
        return 2;
    case 0x12: case 0x13: case 0x1a: case 0x2a: case 0x2e: case 0x2f: case 0x32: case 0x40:
        return 3;
    case 0x0e: case 0x0f: case 0x36: case 0x43: case 0x45: case 0x47:
        return 4;
    case 0x1f: return 6;
    case 0x07: case 0x09: case 0x31: return 12;
    default: return -1;
    }
}
float transform(const std::array<float,12> &m,int row,float x,float y,float z)
{
    return ((m[9+row]+x*m[row])+y*m[row+3])+z*m[row+6];
}
}

bool VRRacingGeometry::implements(unsigned command)
{
    return arguments(command)>=0;
}

void VRRacingGeometry::restore(const VRRacingGeometry &other)
{
    auto *current_tables=tables;
    auto *current_scenery=scenery;
    *this=other;
    tables=current_tables;
    scenery=current_scenery;
}

void VRRacingGeometry::export_state(uint32_t *local,uint32_t *extended) const
{
    local[7]=0x130+12*std::min(depth,7u);
    local[9]=depth;
    local[0x68]=vr_float_bits(accumulator);
    local[0x69]=course_word(0x10+track);
    local[0x6a]=course_word(0x20+track);
    std::memcpy(extended+0x130,matrices.data(),sizeof(matrices));
    std::memcpy(extended+0x40,sphere.data(),sizeof(sphere));
    std::memcpy(extended+0x120,box.data(),sizeof(box));
    extended[0x20]=vr_float_bits(circle[0]);
    extended[0x21]=vr_float_bits(circle[1]);
    extended[0x23]=vr_float_bits(circle[2]);
}

void VRRacingGeometry::reset()
{
    *this=VRRacingGeometry(tables,scenery);
}

void VRRacingGeometry::rotate(Matrix &matrix,unsigned axis,unsigned angle) const
{
    const int a=(axis+1)%3*3,b=(a+3)%9;
    const float s=sine(angle),c=sine(angle+0x4000);
    for (int row=0;row<3;++row) {
        const float first=matrix[a+row],second=matrix[b+row];
        matrix[a+row]=c*first-s*second;
        matrix[b+row]=s*first+c*second;
    }
}

// FEAD67 pushes a child's pose. The display-list call and the later pop
// still observe the same stack slot and command input latches.
bool VRRacingGeometry::push_translated_yaw(const VRPoint &position, int16_t heading)
{
    if (!ready() || depth >= 7) return false;
    matrices[depth + 1] = matrices[depth];
    auto &pose = matrices[++depth];
    for (int row = 0; row < 3; ++row)
        pose[9 + row] = transform(pose,row,position.x,position.y,position.z);
    const uint32_t angle = uint32_t(int32_t(heading));
    rotate(pose,1,angle);
    argument[0] = angle;
    argument[1] = vr_float_bits(position.y);
    argument[2] = vr_float_bits(position.z);
    cmd = 0x15;
    received = expected = 1;
    destination = 0;
    return true;
}

// The car update at FEDA02 constructs one temporary yaw matrix and projects
// its four contact points. Keep the popped slot and last input latches for
// subsequent cabinet code that inspects the geometry processor.
bool VRRacingGeometry::car_corners(const VRPoint &position,int16_t heading,
                                   const std::array<VRPoint,4> &offsets,std::array<VRPoint,4> &world)
{
    if (!ready() || depth>=7) return false;
    auto &pose=matrices[depth+1];
    pose={1,0,0,0,1,0,0,0,1,0,0,0};
    for (int row=0;row<3;++row)
        pose[9+row]=transform(pose,row,position.x,position.y,position.z);
    rotate(pose,1,unsigned(heading));
    for (unsigned i=0;i<offsets.size();++i) {
        const auto &p=offsets[i];
        world[i]={transform(pose,0,p.x,p.y,p.z),transform(pose,1,p.x,p.y,p.z),transform(pose,2,p.x,p.y,p.z)};
    }
    argument[0]=vr_float_bits(offsets.back().x);
    argument[1]=vr_float_bits(offsets.back().y);
    argument[2]=vr_float_bits(offsets.back().z);
    received=expected=destination=0;
    cmd=0x06;
    return true;
}

float VRRacingGeometry::sine(unsigned a) const
{
    unsigned i=a&0x3fff;
    if (a&0x4000) i=std::min(0x4000-i,0x3fffu);
    return vr_bits_float(tables[i]^((a&0x8000)<<16));
}

float VRRacingGeometry::invsqrt(float value) const
{
    uint32_t v=vr_float_bits(value);
    unsigned i=0xc000u | (0x2000u^((v>>10)&0x3ffe));
    uint32_t adjustment=(63u-((v>>24)&127))<<23;
    float slope=vr_bits_float((tables[i]+adjustment)&0x7fffffff);
    float intercept=vr_bits_float(tables[i+1]+adjustment);
    float normalized=vr_bits_float((v&0x807fffffu)|0x3f800000u);
    return intercept-normalized*slope;
}

uint32_t VRRacingGeometry::angle(float x,float y) const
{
    float ax=std::fabs(x), ay=std::fabs(y), difference=ax-ay;
    float low=std::min(ax,ay), high=std::max(ax,ay);
    float reciprocal=vr_reciprocal(tables+0x8000,high);
    unsigned index=uint32_t(int32_t(reciprocal*(low*16384.0f)))&0xffff;
    uint32_t word=tables[0x4000+std::min(index,0x3fffu)];
    uint16_t sum=uint16_t((word>>16)+word);
    for (unsigned place:{1u,16u,256u})
        if (sum&place) word-=((word&(15*place))==14*place) ? place : place<<16;
    bool sx=std::signbit(x),sy=std::signbit(y),swapped=std::signbit(difference);
    if (sx^sy^swapped) word>>=16;
    if (swapped) word+=0x4000;
    if ((sx&&!swapped)||(sy&&swapped)) word+=0x8000;
    return uint32_t(int32_t(int16_t(word)));
}

VRRoadQuad VRRacingGeometry::quad(unsigned index) const
{
    VRRoadQuad result;
    unsigned base=course_word(0x20+track)+16*index;
    // Reads wrap within the selected 0x8000-word ROM page.
    if ((base&0x7fff)<=0x7ff0) {
        std::memcpy(&result,scenery+(base&0x7ffff),sizeof(result));
        return result;
    }
    uint32_t values[16];
    for (unsigned i=0;i<16;++i) values[i]=course_word((base&~0x7fffu)|((base+i)&0x7fff));
    static_assert(sizeof(values)==sizeof(result));
    std::memcpy(&result,values,sizeof(result));
    return result;
}

void VRRacingGeometry::lookup(float height,unsigned list,float x,float z,VRGeometryReply &out) const
{
    const unsigned base=course_word(0x10+track)+list;
    const unsigned count=course_word(base);
    unsigned hits=0, best_index=0;
    float best=0,nearest=0;
    for (unsigned i=0;i<count && i<0x8000;++i) {
        unsigned index=course_word((base&~0x7fffu)|((base+i+1)&0x7fff));
        auto q=quad(index);
        if (!vr_quad_contains(q.corners,x,z)) continue;
        float surface=vr_quad_height(tables+0x8000,q.corners,x,z);
        float distance=std::fabs(height-std::fabs(surface));
        if (!hits || distance<=nearest) { best=surface; nearest=distance; best_index=index; }
        ++hits;
    }
    out.store(destination+1,hits);
    if (hits) {
        out.store(destination+1,vr_float_bits(best));
        out.store(destination+2,best_index);
    }
    out.store(destination,0);
}

void VRRacingGeometry::road_contact(uint32_t height,uint32_t list,uint32_t x,uint32_t z,VRGeometryReply &out)
{
    cmd=0x36;
    received=expected=4;
    destination=0;
    argument[0]=height; argument[1]=list; argument[2]=x; argument[3]=z;
    lookup(vr_bits_float(height),list,vr_bits_float(x),vr_bits_float(z),out);
}

bool VRRacingGeometry::input(uint32_t value,VRGeometryReply &out)
{
    if (!started) {
        if (((value>>23)&63)==8) { started=true; depth=0; }
        return true;
    }
    if (received==expected) {
        cmd=(value>>23)&0xff;
        int n=arguments(cmd);
        if (n<0) return false;
        expected=unsigned(n);
        received=0;
        destination=value&0x1fff;
    } else {
        argument[received++]=value;
        if (cmd==0x36 && received==1) out.store(destination,0xffffffff);
        if ((cmd==0x44 || cmd==0x45 || cmd==0x47) && received==2) {
            dx=vr_bits_float(value)*sine(argument[0]);
            dz=vr_bits_float(value)*sine(argument[0]+0x4000);
            if (cmd!=0x45) { out.push(vr_float_bits(dx)); out.push(vr_float_bits(dz)); }
        }
    }
    if (received==expected) execute(out);
    return true;
}

uint32_t VRRacingGeometry::binary_result(unsigned op,float left,float right) const
{
    switch (op) {
    case 0: return vr_float_bits(left+right);
    case 1: return vr_float_bits(left-right);
    case 2: return vr_float_bits(left*right);
    default: return vr_float_bits(left*vr_reciprocal(tables+0x8000,right));
    }
}

// The program issued a zero-address header and both arguments. Preserve its
// final command and argument latches for subsequent partial commands or saves.
uint32_t VRRacingGeometry::binary(unsigned operation,uint32_t left,uint32_t right)
{
    cmd=operation;
    received=expected=2;
    destination=0;
    argument[0]=left;
    argument[1]=right;
    return binary_result(operation,vr_bits_float(left),vr_bits_float(right));
}

void VRRacingGeometry::execute(VRGeometryReply &out)
{
    auto f=[&](unsigned i){ return vr_bits_float(argument[i]); };
    auto emit=[&](float value){ out.push(vr_float_bits(value)); };
    auto &matrix=matrices[std::min(depth,7u)];
    auto distance=[&](float squared){ return squared*invsqrt(squared); };
    switch (cmd) {
    case 0x00: case 0x01: case 0x02: case 0x03:
        out.push(binary_result(cmd,f(0),f(1))); break;
    case 0x04: {
        float quotient=f(0)*vr_reciprocal(tables+0x8000,f(1));
        emit(f(0)-quotient*f(1));
        break;
    }
    case 0x05:
        if (depth<7) matrices[depth+1]=matrix;
        ++depth;
        break;
    case 0x06: if (depth) --depth; break;
    case 0x07: for (unsigned i=0;i<12;++i) matrix[i]=f(i); break;
    case 0x08: depth=0; break;
    case 0x09: {
        Matrix product;
        for (int col=0;col<4;++col) for (int row=0;row<3;++row) {
            unsigned i=3*col;
            float pair=f(i)*matrix[row]+f(i+1)*matrix[row+3];
            // The pipelined first two translation rows add the old origin
            // before the third product. The last row adds it afterwards.
            if (col==3 && row<2) pair+=matrix[9+row];
            float dot=pair+f(i+2)*matrix[row+6];
            product[i+row]=(col==3 && row==2) ? dot+matrix[11] : dot;
        }
        matrix=product;
        break;
    }
    case 0x0a: out.push(angle(f(0),f(1))); break;
    case 0x0d: track=argument[0]; break;
    case 0x0e: for (unsigned i=0;i<4;++i) sphere[i]=f(i); break;
    case 0x0f: out.push(angle(f(0)-f(2),f(1)-f(3))); break;
    case 0x19: out.push(depth); break;
    case 0x10: matrix={1,0,0,0,1,0,0,0,1,0,0,0}; break;
    case 0x11: for (float v:matrix) emit(v); break;
    case 0x12: for (int row=0;row<3;++row) matrix[9+row]=transform(matrix,row,f(0),f(1),f(2)); break;
    case 0x13: for (unsigned i=0;i<9;++i) matrix[i]*=f(i/3); break;
    case 0x14: case 0x15: case 0x16: rotate(matrix,cmd-0x14,argument[0]); break;
    case 0x18: case 0x2c: case 0x30: {
        auto q=quad(argument[0]);
        if (cmd==0x18) for (auto p:q.corners) { emit(p.x); emit(p.y); emit(p.z); }
        if (cmd==0x2c) { emit(q.centre.x); emit(q.centre.y); emit(q.centre.z); }
        if (cmd==0x30) out.push(q.info);
        break;
    }
    case 0x1a: for (int row=0;row<3;++row) emit(transform(matrix,row,f(0),f(1),f(2))); break;
    case 0x1b: emit(sine(argument[0])); break;
    case 0x1c: emit(sine(argument[0]+0x4000)); break;
    case 0x1d: emit(sine(argument[0])*f(1)); break;
    case 0x1e: emit(sine(argument[0]+0x4000)*f(1)); break;
    case 0x1f: {
        float x=f(0)-f(3),y=f(1)-f(4),z=f(2)-f(5);
        emit(distance((x*x+y*y)+z*z)); break;
    }
    case 0x22: out.push(uint32_t(int32_t(f(0)))); break;
    case 0x23: emit(float(int32_t(argument[0]))); break;
    case 0x24: accumulator=f(0); break;
    case 0x25: emit(accumulator); break;
    case 0x26: accumulator+=f(0); break;
    case 0x27: accumulator-=f(0); break;
    case 0x28: accumulator*=f(0); break;
    case 0x29: accumulator*=vr_reciprocal(tables+0x8000,f(0)); break;
    case 0x2a: {
        auto q=quad(argument[0]);
        float s=sine(q.info), c=sine(q.info+0x4000), minus_s=sine(q.info+0x8000);
        float x=f(1), z=f(2);
        float p=(q.corners[0].z-z)*s+(q.corners[0].x-x)*c;
        float r=(q.corners[1].z-z)*s+(q.corners[1].x-x)*c;
        emit(p); emit(r); emit(((p+r)*-1.0f)*0.5f);
        p=(q.corners[1].x-x)*minus_s+(q.corners[1].z-z)*c;
        r=(q.corners[2].x-x)*minus_s+(q.corners[2].z-z)*c;
        emit(p); emit(r); emit(((p+r)*-1.0f)*0.5f);
        break;
    }
    case 0x2d: emit(invsqrt(f(0))); break;
    case 0x2e: case 0x2f: {
        float x=sphere[0]-f(0),y=sphere[1]-f(1),z=sphere[2]-f(2);
        float length=distance((x*x+y*y)+z*z);
        emit((0.f+length)-sphere[3]); if (cmd==0x2f) emit(length); break;
    }
    case 0x31: std::memcpy(box.data(),argument.data(),sizeof(box)); break;
    case 0x32: out.push(vr_quad_contains(box.data(),f(0),f(2)) ? UINT32_MAX : 0); break;
    case 0x36: lookup(f(0),argument[1],f(2),f(3),out); break;
    case 0x40: for (unsigned i=0;i<3;++i) circle[i]=f(i); break;
    case 0x41: case 0x42: {
        float x=circle[0]-f(0), y=circle[1]-f(1);
        float length=distance(x*x+y*y);
        emit((0.f+length)-circle[2]); if (cmd==0x42) emit(length); break;
    }
    case 0x43: {
        float x=f(0)-f(2),y=f(1)-f(3);
        emit(distance(x*x+y*y)); break;
    }
    case 0x45: case 0x47: emit(dx+f(2)); emit(dz+f(3)); break;
    }
}
