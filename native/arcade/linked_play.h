#pragma once
#include "src/games/vr/room_cup.h"
#include "src/games/vr/link.h"
#include "vita_menu.h"
#ifdef VR_LINK_SOUND_CONTINUATION
#include <functional>
#endif

uint32_t arcade_fingerprint(const model1::regions &regions);

class LinkedPlay {
public:
    enum class Result { solo, race, exit };
    Result lobby(model1 &machine, VitaMenu &menu, uint32_t fingerprint, bool test, unsigned test_host,
                 const std::string &notice, std::string address);
    bool advance(model1 &machine);
#ifdef VR_LINK_DRIVE_REPORT
    bool paused_during_step{};
#endif
#ifdef VR_LINK_SOUND_CONTINUATION
    std::function<void()> finish_pending_audio;
#endif
    const std::string &error() const { return session.error(); }
    model1_lan cabinet;
    bool show_scores(VitaMenu &menu) const;

private:
    game::vr::room_cup cup;
    lan_session session{game::vr::room_config};
    Result run_lobby(model1 &machine, VitaMenu &menu, uint32_t fingerprint, bool test, unsigned test_host,
                     const std::string &notice, std::string address, const char *name, const char *title, bool internet);
    bool open_host(const char *name, const char *title, int limit);
    bool prepare(model1 &machine, uint32_t fingerprint, std::span<const uint8_t> packet);
    void start_room(model1 &machine, uint32_t fingerprint);
};
