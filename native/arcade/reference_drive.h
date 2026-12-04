#pragma once
#include "src/machine/model1.h"
#include <cstdio>
#include <string>

// Keep the cabinet inputs in step with reference/arcade-drive.lua, which applies
// changes at the end of each video frame. Align the driving sequence to green.
struct VRReferenceDrive {
    std::string directory;
    int course=2;
    explicit VRReferenceDrive(const std::string &path) : directory(path+"/") {}
    bool select_course(std::string_view name)
    {
        if (name=="big-forest") course=2;
        else if (name=="bay-bridge") course=0;
        else if (name=="acropolis") course=1;
        else return false;
        return true;
    }
    bool open()
    {
        trace=fopen((directory+"compare-drive.csv").c_str(),"w");
        return trace && fputs("tick,x_bits,y_bits,z_bits,yaw,kmh,rpm,wheel,gas,brake\n",trace)>=0;
    }
    int green=0;
    unsigned last_phase=0;
    FILE *trace=nullptr,*sound=nullptr;
    struct Controls {
        bool coin,start,up,gas,brake;
        uint8_t wheel;
    };
    Controls controls(model1 &machine,int frame) const
    {
        const int done=frame-1;
        const int tick=green ? done-green : -1;
        const bool coin=(done>=3000 && done<3006) || (done>=3060 && done<3066);
        const bool start=done>=3120 && done<3126;
        const bool up=(tick>=94 && tick<100) || (tick>=184 && tick<190);
        const int menu_wheel=course==0 ? 176 : course==1 ? 224 : 128;
        const bool selecting=done>=3068 && tick<0 && machine.read8(0x501138)==0x10;
        const int wheel=selecting ? menu_wheel : tick>=170 && tick<190 ? 146 : 128;
        return {coin,start,up,tick>=0 && tick<380,tick>=380 && tick<540,uint8_t(wheel)};
    }
    void input(model1 &machine,int frame) const
    {
        const Controls pad=controls(machine,frame);
        machine.m_inputs[0]=uint8_t(~((pad.coin?1:0)|(pad.start?0x10:0)));
        machine.m_inputs[1]=uint8_t(~(pad.up?0x20:0));
        machine.set_analog_input(0,pad.wheel);
        machine.set_analog_input(1,pad.gas?192:56);
        machine.set_analog_input(2,pad.brake?160:56);
    }
    bool record(model1 &machine,int frame)
    {
        const unsigned phase=machine.read8(0x501138);
        if(frame<=3126) return false;
        if(!green && phase==0x14) {
            if (machine.read8(0x501934)!=course)
                throw std::runtime_error("Unexpected comparison course "+std::to_string(machine.read8(0x501934))+", expected "+std::to_string(course));
            green=frame;
        }
        int tick=green ? frame-green : -1;
        const char *picture_name=nullptr;
        if(phase==0x12 && last_phase!=phase) {
            picture_name="compare-grid.argb";
            sound=fopen((directory+"compare-stereo.s16").c_str(),"wb");
        }
        if(tick==0) picture_name="compare-green.argb";
        if(tick==324) picture_name="compare-driving.argb";
        if(picture_name) {
            if(FILE *out=fopen((directory+picture_name).c_str(),"wb")) {
                const auto &view=machine.frame();
                fwrite(view.data(),4,size_t(view.width())*view.height(),out);
                fclose(out);
            }
        }
        if(sound && !machine.m_audio_out.empty()) fwrite(machine.m_audio_out.data(),sizeof(int16_t),machine.m_audio_out.size(),sound);
        if(tick>=0 && trace) {
            fprintf(trace,"%d,%08x,%08x,%08x,%04x,%u,%u,%d,%u,%u\n",tick,
                machine.read32(0x400d1e),machine.read32(0x400d22),machine.read32(0x400d26),
                machine.read16(0x400d36),machine.read32(0x400d14),machine.read32(0x400e5a),
                (int32_t)machine.read32(0x501060),machine.read32(0x501064),machine.read32(0x501068));
        }
        last_phase=phase;
        return tick==600;
    }
    bool close_recording()
    {
        bool ok=true;
        if (trace) { ok=fclose(trace)==0; trace=nullptr; }
        if (sound) { ok=(fclose(sound)==0) && ok; sound=nullptr; }
        return ok;
    }
    ~VRReferenceDrive(){close_recording();}
};
