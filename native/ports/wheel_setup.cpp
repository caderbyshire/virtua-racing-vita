#include "wheel_profile.h"
#include <SDL3/SDL_main.h>

int main(int, char **) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) return 1;
    SDL_Window *window;
    SDL_Renderer *renderer;
    if (!SDL_CreateWindowAndRenderer("VR Linked - Steering Wheel Setup", 880, 300, 0, &window, &renderer)) return 1;
    SDL_SetRenderLogicalPresentation(renderer, 880, 300, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    Setup setup;
    std::vector<SDL_JoystickID> devices;
    auto refresh = [&] {
        int count = 0;
        auto *ids = SDL_GetJoysticks(&count);
        devices.clear();
        for (int i = 0; i < count; i++) devices.push_back(ids[i]);
        SDL_free(ids);
        if (setup.wheel && SDL_JoystickConnected(setup.wheel)) return;
        if (!devices.empty()) {
            auto first = std::find_if(devices.begin(), devices.end(), [](auto id) { return SDL_GetJoystickTypeForID(id) == SDL_JOYSTICK_TYPE_WHEEL; });
            setup.select(first == devices.end() ? devices.front() : *first);
        } else if (setup.wheel) {
            SDL_CloseJoystick(setup.wheel); setup.wheel = nullptr; setup.step = -1;
        }
    };
    refresh();
    bool running = true;
    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) running = false;
            if (e.type == SDL_EVENT_JOYSTICK_ADDED || e.type == SDL_EVENT_JOYSTICK_REMOVED) refresh();
            if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
                if (e.key.key == SDLK_ESCAPE) running = false;
                if (!setup.wheel) continue;
                if (setup.step == -1 && e.key.key == SDLK_TAB && !devices.empty()) {
                    auto chosen = std::find(devices.begin(), devices.end(), SDL_GetJoystickID(setup.wheel));
                    setup.select(devices[(chosen - devices.begin() + 1) % devices.size()]);
                } else if (e.key.key == SDLK_RETURN) {
                    if (setup.step < 3) setup.capture();
                    else if (!setup.buttonStep() && setup.save()) {
                        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Steering wheel ready",
                            "Settings saved. Start or reopen Virtua Racing Linked to use this wheel.", window);
                        running = false;
                    }
                } else if (e.key.key == SDLK_SPACE && setup.buttonStep()) { ++setup.step; setup.feedback.clear(); }
            }
            if (!setup.wheel || !setup.buttonStep()) continue;
            if (e.type == SDL_EVENT_JOYSTICK_BUTTON_DOWN && e.jbutton.which == SDL_GetJoystickID(setup.wheel))
                setup.assign("b" + std::to_string(e.jbutton.button));
            if (e.type == SDL_EVENT_JOYSTICK_HAT_MOTION && e.jhat.which == SDL_GetJoystickID(setup.wheel) &&
                (e.jhat.value == 1 || e.jhat.value == 2 || e.jhat.value == 4 || e.jhat.value == 8))
                setup.assign("h" + std::to_string(e.jhat.hat) + "." + std::to_string(e.jhat.value));
        }
        SDL_SetRenderDrawColor(renderer, 16, 24, 29, 255);
        SDL_RenderClear(renderer);
        SDL_SetRenderDrawColor(renderer, 232, 240, 240, 255);
        SDL_SetRenderScale(renderer, 1.5f, 1.5f);
        const char *name = setup.wheel ? SDL_GetJoystickName(setup.wheel) : nullptr;
        SDL_RenderDebugText(renderer, 16, 16, name ? name : "Connect a USB steering wheel.");
        const char *line = "Press Enter to save your wheel profile.";
        if (setup.step < 0) line = "Turn the wheel and press both pedals once. Then centre and release.";
        else if (setup.step == 0) line = "Hold the wheel fully RIGHT and press Enter.";
        else if (setup.step == 1) line = "Centre the wheel. Hold ONLY the accelerator fully and press Enter.";
        else if (setup.step == 2) line = "Release the accelerator. Hold ONLY the brake fully and press Enter.";
        else if (setup.buttonStep()) line = prompts[setup.step - 3];
        if (setup.wheel) SDL_RenderDebugText(renderer, 16, 54, line);
        SDL_RenderDebugText(renderer, 16, 83, setup.step < 0 ? "Tab selects a device. Enter records neutral." :
            setup.buttonStep() ? "Space skips this button." : "");
        SDL_RenderDebugText(renderer, 16, 114, setup.feedback.c_str());
        SDL_RenderDebugText(renderer, 16, 156, "Esc cancels setup.");
        SDL_RenderPresent(renderer);
        SDL_Delay(16);
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    return 0;
}
