#include "model1_romset.h"
#include "rom_pack.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <cstdio>
#include <unistd.h>

namespace fs = std::filesystem;

int main(int argc, char **argv) {
    const bool interactive = argc == 1;
    fs::path temporary;
    int status = 0;
    std::string message;
    try {
        if (argc != 1 && argc != 3)
            throw std::runtime_error("Usage: builder [rom-folder output.vrdata]");
        if (interactive && SDL_GetBasePath()) fs::current_path(SDL_GetBasePath());
        const fs::path inputs = interactive ? "roms" : argv[1];
        const fs::path output = interactive ? vr_pack::filename : argv[2];
        for (const char *name : {"vr.zip", "model1io.zip"})
            if (!fs::is_regular_file(inputs / name))
                throw std::runtime_error(std::string("Place your ") + name + " in the roms folder and open the builder again.");
        auto data = romset::load(*romset::find("vr"), {(inputs / "vr.zip").string(), (inputs / "model1io.zip").string()});
        if (!data.ok) throw std::runtime_error(data.error);
        temporary = output;
        temporary += "." + std::to_string(getpid()) + ".tmp";
        vr_pack::write(temporary, data.regions);
        if (!SDL_RenamePath(temporary.string().c_str(), output.string().c_str()))
            throw std::runtime_error(SDL_GetError());
        message = "Ready to race. Open Virtua Racing Linked on this computer. For Android, install the APK and import VR Linked.vrdata.";
    } catch (const std::exception &e) {
        status = 1;
        message = e.what();
    }
    std::error_code ec;
    if (!temporary.empty()) fs::remove(temporary, ec);
    if (interactive) SDL_ShowSimpleMessageBox(status ? SDL_MESSAGEBOX_ERROR : SDL_MESSAGEBOX_INFORMATION,
        "VR Linked ROM Builder", message.c_str(), nullptr);
    fprintf(status ? stderr : stdout, "%s\n", message.c_str());
    return status;
}
