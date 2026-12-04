#pragma once
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdint>
#include <psp2/ctrl.h>

struct VitaControls {
    enum Action { coin, start, accelerate, brake, shift_up, shift_down, red, blue, yellow, green, cycle, rear, count };
    static constexpr std::array<const char *,count> labels={"Coin","Start","Accelerator","Brake","Shift up","Shift down",
        "Red view","Blue view","Yellow view","Green view","Cycle camera","Rear view"};
    static constexpr std::array<const char *,12> names={"Unassigned","Select","Start","R","L","D-pad right","D-pad left",
        "Square","Triangle","Circle","Cross","D-pad down"};
    static constexpr std::array<unsigned,12> bits={0,SCE_CTRL_SELECT,SCE_CTRL_START,SCE_CTRL_RTRIGGER,SCE_CTRL_LTRIGGER,
        SCE_CTRL_RIGHT,SCE_CTRL_LEFT,SCE_CTRL_SQUARE,SCE_CTRL_TRIANGLE,SCE_CTRL_CIRCLE,SCE_CTRL_CROSS,SCE_CTRL_DOWN};
    std::array<unsigned,count> keys{1,2,3,4,5,6,7,8,9,10,0,0};
    bool right_stick=false, stick_pedals=false;

    uint8_t pedal(Action action, uint32_t buttons, uint8_t right_y) const {
        const bool gas = action == accelerate;
        const int idle = 56, full = gas ? 192 : 160;
        if (held(action, buttons)) return full;
        if (!stick_pedals) return idle;
        // Keep a neutral zone on both sides of centre. Scale each half to its cabinet pedal stop.
        const int distance = gas ? 115 - int(right_y) : int(right_y) - 140;
        return idle + std::max(0, distance) * (full - idle) / 115;
    }

    bool held(Action action, uint32_t buttons) const {
        return (buttons & bits[keys[action]]) != 0;
    }
    void change(unsigned action, int direction) {
        const int choices = int(names.size());
        const unsigned next = (int(keys[action]) + direction + choices) % choices;
        if (next) {
            auto previous = std::find(keys.begin(), keys.end(), next);
            if (previous != keys.end()) *previous = keys[action];
        }
        keys[action] = next;
    }
    void load() {
        FILE *f = fopen("ux0:data/virtua-racing/pad.cfg", "r");
        if (!f) return;
        VitaControls saved;
        unsigned stick = 0, used = 0;
        bool ok = fscanf(f, "PAD1 %u", &stick) == 1 && stick < 2;
        for (auto &key : saved.keys) {
            if (fscanf(f, "%u", &key) != 1 || key >= names.size() || (key && (used & (1u << key)))) {
                ok = false;
                break;
            }
            used |= 1u << key;
        }
        unsigned pedals = 0;
        int extra = fscanf(f, "%u", &pedals);
        ok = ok && (extra == EOF || (extra == 1 && pedals <= 1));
        saved.stick_pedals = pedals == 1;
        fclose(f);
        if (ok) {
            saved.right_stick = stick;
            *this = saved;
        }
    }
    bool save() const {
        const char *tmp = "ux0:data/virtua-racing/pad.tmp";
        FILE *f = fopen(tmp, "w");
        if (!f) return false;
        bool ok = fprintf(f, "PAD1 %d", right_stick) > 0;
        for (unsigned key : keys) {
            if (fprintf(f, " %u", key) < 0) ok = false;
        }
        if (fprintf(f, " %d\n", stick_pedals) < 0) ok = false;
        return fclose(f) == 0 && ok && rename(tmp, "ux0:data/virtua-racing/pad.cfg") == 0;
    }
};
