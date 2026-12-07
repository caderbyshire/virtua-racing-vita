#pragma once
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

struct Axis {
    int index = -1;
    int rest = 0;
    int end = 0;
    std::string binding(bool steering) const {
        const bool inverted = end < rest;
        std::string axis = "a" + std::to_string(index);
        if (!steering && std::abs(rest) < 10000)
            return (inverted ? "-" : "+") + axis;
        return axis + (inverted ? "~" : "");
    }
};

static constexpr std::array<const char *, 7> functions = {
    "a", "b", "start", "back", "y", "dpup", "dpdown"
};
static constexpr std::array<const char *, 7> prompts = {
    "Press the shift-up paddle.", "Press the shift-down paddle.", "Press your Start button.",
    "Press your pause/menu button.", "Press the change-view button.",
    "Press menu Up (also inserts a coin).", "Press menu Down."
};

struct Setup {
    SDL_Joystick *wheel = nullptr;
    std::vector<Sint16> rest;
    std::array<Axis, 3> axes;
    std::array<std::string, functions.size()> buttons;
    int step = -1;
    std::string feedback;

    ~Setup() { SDL_CloseJoystick(wheel); }

    void select(SDL_JoystickID id) {
        SDL_CloseJoystick(wheel);
        wheel = SDL_OpenJoystick(id);
        rest.clear();
        axes = {};
        buttons = {};
        step = -1;
        feedback = wheel ? "" : SDL_GetError();
    }

    void capture() {
        if (!wheel || !SDL_JoystickConnected(wheel)) return;
        SDL_UpdateJoysticks();
        if (step == -1) {
            rest.resize(SDL_GetNumJoystickAxes(wheel));
            for (size_t i = 0; i < rest.size(); ++i) rest[i] = SDL_GetJoystickAxis(wheel, i);
            step = 0;
        } else if (step < 3) {
            Axis moved;
            int largest = 8000;
            for (size_t i = 0; i < rest.size(); ++i) {
                const int value = SDL_GetJoystickAxis(wheel, i);
                if (step && int(i) == axes[0].index) continue;
                const int span = value - rest[i];
                if (step == 2 && int(i) == axes[1].index &&
                    (std::abs(rest[i]) >= 10000 || (span > 0) == (axes[1].end > axes[1].rest))) continue;
                if (std::abs(span) <= largest) continue;
                largest = std::abs(span);
                moved = {int(i), rest[i], value};
            }
            if (moved.index < 0) { feedback = "No new axis movement. Hold the control fully and press Enter."; return; }
            axes[step++] = moved;
        }
        feedback.clear();
    }

    bool buttonStep() const { return step >= 3 && step < 3 + int(functions.size()); }

    void assign(std::string value) {
        if (!buttonStep()) return;
        if (std::find(buttons.begin(), buttons.end(), value) != buttons.end()) {
            feedback = "Already assigned. Use a different control or press Space to skip.";
            return;
        }
        buttons[step++ - 3] = std::move(value);
        feedback.clear();
    }

    std::string mapping() const {
        char guid[33];
        SDL_GUIDToString(SDL_GetJoystickGUID(wheel), guid, sizeof guid);
        std::string line = std::string(guid) + ",VR Linked wheel,leftx:" + axes[0].binding(true)
            + ",righttrigger:" + axes[1].binding(false) + ",lefttrigger:" + axes[2].binding(false) + ",";
        for (size_t i = 0; i < functions.size(); ++i)
            if (!buttons[i].empty()) line += std::string(functions[i]) + ":" + buttons[i] + ",";
        return line;
    }

    bool save() {
        const std::string line = mapping();
        if (SDL_AddGamepadMapping(line.c_str()) < 0) { feedback = SDL_GetError(); return false; }
        const auto file = std::filesystem::path(SDL_GetBasePath()) / "wheel-mappings.txt";
        const auto temporary = file.string() + ".tmp";
        std::ifstream input(file);
        std::ofstream output(temporary, std::ios::binary);
        for (std::string old; std::getline(input, old);)
            if (old.substr(0, 32) != line.substr(0, 32)) output << old << '\n';
        input.close();
        output << line << '\n';
        output.close();
        if (!output || !SDL_RenamePath(temporary.c_str(), file.string().c_str())) {
            feedback = "Could not save. Extract the game into a writable folder.";
            return false;
        }
        return true;
    }
};
