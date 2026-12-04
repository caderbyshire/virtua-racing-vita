#pragma once
#include <SDL3/SDL.h>
#include "vita_controls.h"
#include <array>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

class model1;
class game_host;

struct VitaSettings {
    // Version 1 profiles used 0 for Arcade and 1 for Full.
    int distance = 0;
    const char *distance_key() const {return distance==2?"nearby":distance==1?"extended":"arcade";}
    const char *distance_label() const {return distance==2?"nearby":distance==1?"full":"arcade";}
    bool detailed_cars = false;
    bool show_fps = false, pc_style = false;
    int volume = 100, music = 100, effects = 100, brightness = 100, gamma = 100;
    int fps = 60, shape = 0, arcade_coin = 0;
    int renderer3d = 0;
    bool diagnostic_rendering = false;
    bool enhanced_gxm = false;
    VitaControls controls;
    void load();
    bool save() const;
    void apply(model1 &machine, SDL_AudioStream *audio) const;
};

class VitaMenu {
public:
    enum class Action { resume, multiplayer, reset, service, quit, exit };
    enum class Ink { white, muted, yellow, dark };
    struct Binding { const char *key, *action; };

    explicit VitaMenu(SDL_Renderer *renderer) : renderer(renderer) {}
    ~VitaMenu() { close(); }
    void close();
    Action pause(model1 &machine, VitaSettings &settings, game_host &host, SDL_AudioStream *audio, int &selection, int &country);
    bool begin(std::string_view heading, bool wide = false);
    bool finish();
    void row(int y, std::string_view label, bool selected, std::string_view value = {});
    void text(int x, int baseline, std::string_view value, int size = 24, Ink ink = Ink::white,
              int max_width = 900);
    void note(std::string_view value);
    void footer(std::initializer_list<Binding> bindings);
    void standings(const std::vector<std::string> &lines);
    void panel(int x, int y, int w, int h);
private:
    struct Glyph { SDL_FRect source{}; int left{}, top{}, advance{}; };
    struct Font { SDL_Texture *texture{}; int size{}; std::array<Glyph,95> glyphs{}; };
    bool load_font(Font &font, const char *path);
    bool load();
    float label(const Font &font, float x, float baseline, std::string_view value,
                int size, Ink ink, int max_width, bool draw);
    void box(int x,int y,int w,int h,SDL_Color color);
    SDL_Renderer *renderer;
    SDL_Texture *backdrop{}, *highlight{};
    Font body, title;
};
