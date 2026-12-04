#include "vita_room_menu.h"
#include <cstdio>
#include <psp2/ctrl.h>

namespace {
constexpr char config[] = "ux0:data/virtua-racing/room-names.cfg";
constexpr char temporary[] = "ux0:data/virtua-racing/room-names.tmp";
constexpr std::string_view keys = "ABCDEFGHIJ" "KLMNOPQRST" "UVWXYZ0123" "456789.- ";
constexpr std::size_t name_limit = 10; // Original arcade-lan discovery and roster fields.

bool valid(const std::string &s)
{
    return !s.empty() && s.size() <= name_limit && s.find_first_not_of(keys) == s.npos &&
           s.find_first_not_of(' ') != s.npos;
}

unsigned pressed_buttons(unsigned &previous)
{
    SceCtrlData pad{};
    sceCtrlPeekBufferPositive(0, &pad, 1);
    unsigned pressed = pad.buttons & ~previous;
    previous = pad.buttons;
    return pressed;
}

enum class Edit { cancel, save, exit };

Edit edit_name(VitaMenu &menu, const char *title, std::string &name)
{
    std::string draft = name;
    bool replace = true;
    unsigned previous = ~0u;
    int column = 0, row = 0;
    for (;;) {
        unsigned pressed = pressed_buttons(previous);
        if (pressed & SCE_CTRL_CIRCLE) return Edit::cancel;
        if (pressed & SCE_CTRL_UP) row = (row + 3) % 4;
        if (pressed & SCE_CTRL_DOWN) row = (row + 1) % 4;
        int columns = row == 3 ? 9 : 10;
        if (column >= columns) column = columns - 1;
        if (pressed & SCE_CTRL_LEFT) column = (column + columns - 1) % columns;
        if (pressed & SCE_CTRL_RIGHT) column = (column + 1) % columns;
        if (pressed & SCE_CTRL_SQUARE) {
            replace = false;
            if (!draft.empty()) draft.pop_back();
        }
        if (pressed & SCE_CTRL_CROSS) {
            if (replace) draft.clear();
            replace = false;
            if (draft.size() < name_limit) draft += keys[row * 10 + column];
        }
        if ((pressed & SCE_CTRL_START) && valid(draft)) {
            name = draft.substr(draft.find_first_not_of(' '), draft.find_last_not_of(' ') - draft.find_first_not_of(' ') + 1);
            return Edit::save;
        }
        if (!menu.begin(title)) return Edit::exit;
        menu.panel(34, 144, 433, 50);
        menu.text(48, 179, draft + "_", 32, VitaMenu::Ink::white);
        for (int i = 0; i < int(keys.size()); ++i) {
            int x = 35 + i % 10 * 43, y = 204 + i / 10 * 43;
            bool chosen = i == row * 10 + column;
            if (chosen) menu.panel(x, y, 40, 40);
            auto label = keys[i] == ' ' ? std::string_view("_") : keys.substr(i, 1);
            menu.text(x + 10, y + 30, label, 27, chosen ? VitaMenu::Ink::yellow : VitaMenu::Ink::muted);
        }
        menu.note(replace ? "Choose a letter to replace the current name." : "Up to 10 characters. The underscore key adds a space.");
        menu.footer({{"D-pad","Move"},{"Cross","Type"},{"Square","Delete"},{"Start","Save"},{"Circle","Back"}});
        if (!menu.finish()) return Edit::exit;
        SDL_Delay(12);
    }
}
}

void VitaRoomMenu::load()
{
    FILE *f = fopen(config, "r");
    if (!f) return;
    char a[12]{}, b[12]{};
    if (fgets(a, sizeof(a), f) && fgets(b, sizeof(b), f)) {
        std::string first(a), second(b);
        if (!first.empty() && first.back() == '\n') first.pop_back();
        if (!second.empty() && second.back() == '\n') second.pop_back();
        if (valid(first) && valid(second)) { racer = first; room = second; }
    }
    fclose(f);
}

bool VitaRoomMenu::save() const
{
    FILE *f = fopen(temporary, "w");
    if (!f) return false;
    bool ok = fprintf(f, "%s\n%s\n", racer.c_str(), room.c_str()) > 0;
    return fclose(f) == 0 && ok && rename(temporary, config) == 0;
}

VitaRoomMenu::Choice VitaRoomMenu::choose(VitaMenu &menu, std::string message)
{
    constexpr const char *notes[] = {
        "Create a room or find friends on the same Wi-Fi or phone hotspot.",
        "Join a reachable Race Room using its IPv4 address and UDP port.",
        "Choose the name other racers see on the starting grid.",
        "Choose the name friends see when they find your local room."
    };
    unsigned previous = ~0u;
    for (;;) {
        unsigned pressed = pressed_buttons(previous);
        if (pressed & SCE_CTRL_CIRCLE) return Choice::back;
        if (pressed & SCE_CTRL_DOWN) { selected = (selected + 1) % 4; message.clear(); }
        if (pressed & SCE_CTRL_UP) { selected = (selected + 3) % 4; message.clear(); }
        if (pressed & SCE_CTRL_CROSS) {
            if (selected == 0) return Choice::local;
            if (selected == 1) return Choice::internet;
            auto &name = selected == 2 ? racer : room;
            const std::string saved = name;
            Edit result = edit_name(menu, selected == 2 ? "RACER NAME" : "ROOM NAME", name);
            if (result == Edit::exit) return Choice::exit;
            if (result == Edit::save && !save()) { name = saved; message = "Could not save the name to the memory card."; }
            previous = ~0u;
        }
        if (!menu.begin("MULTIPLAYER")) return Choice::exit;
        menu.row(138, "Local Wi-Fi", selected == 0);
        menu.row(186, "Internet", selected == 1, "By address");
        menu.row(234, "Racer name", selected == 2, racer);
        menu.row(282, "Room name", selected == 3, room);
        menu.note(message.empty() ? notes[selected] : message);
        menu.footer({{"D-pad","Choose"},{"Cross","Select"},{"Circle","Back"}});
        if (!menu.finish()) return Choice::exit;
        SDL_Delay(12);
    }
}
