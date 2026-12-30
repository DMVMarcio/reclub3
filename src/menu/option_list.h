#pragma once
#include <functional>
#include <string>
#include <vector>

// Every option of the port that has a row, with what it is set to: the one list behind PC Options in the game's menu
// (options_rows.h) and the launcher (src/launcher/option_page.cpp).
namespace option_list {

inline bool g_no_renderer = false;  // in the launcher, where what the display can do is not known yet

enum class Page {
    Video,
    Graphics,
    Light,
    Colour,
    Surfaces,
    Rays,
    Effects,
    Weather,
    Lens,
    Display,
    Sound,  // not in the game's menu, which has Audio Options
    General,
    Multiplayer,
    Tools  // for tests, only in the panel of the game
};

// of an option that slides, in percent
struct Slide {
    int at = -1;  // none
    int step = 5;
    std::function<void(int percent, bool done)> set;  // while it is held, and once let go
};

struct Option {
    const char* label;              // as menu_text knows it
    std::string value;              // the same, or a number or name as it is
    std::function<void(int)> step;  // -1 or 1; takes effect at once and is saved
    bool restart = false;           // changed since the game started, and waits for the next start
    bool several = false;           // OFF is one of more than two values
    bool action = false;            // nothing to set: something is done
    Slide slide = {};
    bool OnOff() const { return !several && (value == "ON" || value == "OFF"); }
};

std::vector<Option> List(Page page);

}  // namespace option_list
