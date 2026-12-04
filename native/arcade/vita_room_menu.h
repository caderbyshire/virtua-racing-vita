#pragma once
#include "vita_menu.h"

struct VitaRoomMenu {
    enum class Choice { local, internet, back, exit };
    std::string racer = "VITA", room = "VITA ROOM";
    int selected = 0;
    void load();
    Choice choose(VitaMenu &menu, std::string message);
private:
    bool save() const;
};
