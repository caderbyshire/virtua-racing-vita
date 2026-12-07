#pragma once

#include "model1.h"
#include <array>
#include <cstring>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <zlib.h>

namespace vr_pack {
using Regions = model1::regions;
struct Region {
    std::vector<uint8_t> Regions::*bytes;
    unsigned size;
    uint32_t crc;
};
// Each checksum covers one assembled board region, including its unused address space.
inline constexpr Region layout[] = {
    {&Regions::maincpu, 0x2000000, 0x6f11b424}, {&Regions::copro_tables, 0x40000, 0x944283ef},
    {&Regions::copro_data, 0x200000, 0x248d0400}, {&Regions::polygons, 0x1000000, 0x9b1c0d9b},
    {&Regions::sndcpu, 0xc0000, 0x7c3ca6f5}, {&Regions::pcm1, 0x400000, 0xb5253ad2},
    {&Regions::pcm2, 0x400000, 0x91f8c546}, {&Regions::tgp_program, 0x2000, 0x3335a19b},
    {&Regions::ioboard, 0x10000, 0x2d093304}, {&Regions::factory_eeprom, 128, 0x65aac303}
};
inline constexpr char signature[] = "VR Linked board data 1\n";
inline constexpr char filename[] = "VR Linked.vrdata";
inline auto open(const std::filesystem::path &path, const char *mode) {
#ifdef _WIN32
    gzFile file = gzopen_w(path.c_str(), mode);
#else
    gzFile file = gzopen(path.c_str(), mode);
#endif
    if (!file) throw std::runtime_error("Could not open the game data.");
    return std::unique_ptr<gzFile_s, decltype(&gzclose)>(file, gzclose);
}
inline void write(const std::filesystem::path &path, const Regions &regions) {
    auto f = open(path, "wb6");
    if (gzwrite(f.get(), signature, sizeof signature) != sizeof signature)
        throw std::runtime_error("Could not write the game data header.");
    for (const auto &region : layout) {
        const auto &data = regions.*region.bytes;
        if (data.size() != region.size || crc32(0, data.data(), region.size) != region.crc)
            throw std::runtime_error("The arcade ROMs did not reconstruct the expected cabinet data.");
        if (gzwrite(f.get(), data.data(), region.size) != static_cast<int>(region.size))
            throw std::runtime_error("Could not write all game data. Check free space.");
    }
    if (gzclose(f.release()) != Z_OK) throw std::runtime_error("Could not finish the game data.");
}
inline Regions read(const std::filesystem::path &path) {
    auto f = open(path, "rb");
    char header[sizeof signature];
    if (gzread(f.get(), header, sizeof header) != sizeof header || memcmp(header, signature, sizeof header))
        throw std::runtime_error("Choose a VR Linked.vrdata file made with the ROM builder.");
    Regions result;
    result.title = game::id{"vr"};
    for (const auto &region : layout) {
        auto &data = result.*region.bytes;
        data.resize(region.size);
        if (gzread(f.get(), data.data(), region.size) != static_cast<int>(region.size) ||
            crc32(0, data.data(), region.size) != region.crc)
            throw std::runtime_error("The game data is damaged. Build it again from your arcade ZIPs.");
    }
    char extra;
    if (gzread(f.get(), &extra, 1) != 0 || gzclose(f.release()) != Z_OK)
        throw std::runtime_error("Incomplete or unexpected game data.");
    return result;
}
}
