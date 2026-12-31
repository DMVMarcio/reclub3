#include "input/keyboard.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <optional>
#include <string_view>
#include <toml++/toml.hpp>

#include "app/app.h"
#include "core/log.h"
#include "input/bindings.h"
#include "input/key_names.h"
#include "input/key_steering.h"
#include "input/pointer.h"
#include "input/script.h"
#include "input/typing.h"

namespace keyboard {

namespace {

constexpr const char* kTable = "keyboard";
constexpr const char* kGradual = "gradual_steering";
constexpr const char* kKeysOf = "default_keys";  // which of our defaults the file was saved with
constexpr int kLatestKeys = 2;

int EitherSide(const std::string& name) {
    switch (int vk = KeyCode(name)) {
        case VK_LSHIFT:
        case VK_RSHIFT:
            return VK_SHIFT;
        case VK_LCONTROL:
        case VK_RCONTROL:
            return VK_CONTROL;
        default:
            return vk;
    }
}

struct MenuKey {
    int vk;
    const char* name;
    const char* control;
    bool always;  // also where the player gave the key to a button of the menus
};
constexpr MenuKey kMenuKeys[] = {
    {VK_RETURN, "enter", "a", true},
    {VK_ESCAPE, "escape", "b", true},
    {'W', "w", "dpad_up", false},
    {'S', "s", "dpad_down", false},
    {'A', "a", "dpad_left", false},
    {'D', "d", "dpad_right", false},
    {VK_PRIOR, "pageup", "right_trigger", false},
    {VK_NEXT, "pagedown", "left_trigger", false},
    {VK_F1, "f1", "start", false},  // Enter and Escape were its keys
};
constexpr size_t kMenuKeyCount = std::size(kMenuKeys);

struct State {
    std::mutex lock;
    bool enabled = true;
    bool gradual = false;  // steering (immediate by default)
    KeySteering steering;
    // in the order of controls::kAll. Escape stays with its control: it is the key a rebinding cannot give back
    Bindings bindings{
        {"up", "down", "left", "right", "enter, escape", "tab",  "f", "r", "space", "ctrl", "shift", "q", "c", "e",
         "s",  "w",    "a",    "d",     "num8",          "num2", "j", "l", "i",     "k"},
        [](const std::string& a, const std::string& b) { return EitherSide(a) == EitherSide(b); },
        "escape"};
    std::array<std::vector<int>, controls::kCount> codes;  // of the bindings of this version
    std::array<bool, kMenuKeyCount> menu_key{};            // whether each does its work of the menus there
    uint32_t version = 0;
    Place place = Place::Driving;
    std::array<bool, kMenuKeyCount> spent{};  // held since another place, where it did its work
    bool typing = false;                      // a text, and until the last key of it is let go
};

State& Get() {
    static State s;
    return s;
}

void Resolve(State& s) {
    if (s.version == s.bindings.Version()) return;
    s.version = s.bindings.Version();
    for (size_t i = 0; i < controls::kCount; i++) {
        s.codes[i].clear();
        for (const std::string& name : s.bindings.Names(i)) {
            if (int vk = KeyCode(name))
                s.codes[i].push_back(vk);
            else
                LOGR("keyboard: %s has an unknown key, %s", controls::kAll[i].id, name.c_str());
        }
    }
    auto of_menus = [](const controls::Control& c) {
        return c.kind == controls::Digital ||
               (c.kind == controls::Analog && !std::string_view(c.id).ends_with("trigger"));
    };
    for (size_t k = 0; k < kMenuKeyCount; k++) {
        s.menu_key[k] = true;
        for (size_t i = 0; i < controls::kCount && !kMenuKeys[k].always; i++)
            if (of_menus(controls::kAll[i]) && std::ranges::count(s.codes[i], kMenuKeys[k].vk)) s.menu_key[k] = false;
    }
}

// A file from before E entered races and Shift was the nitro: the new keys, unless the player had chosen others. A
// control that had one of them takes the key it gives up
void TakeNewDefaults(Bindings& bindings) {
    auto had = [&](const char* control, const char* key) {
        return bindings.Names(controls::Index(control)) == std::vector<std::string>{key};
    };
    if (!had("x", "e") || !had("white", "shift") || !had("black", "ctrl")) return;
    bindings.Rebind(controls::Index("white"), "e");
    bindings.Rebind(controls::Index("black"), "c");
    if (had("b", "backspace")) bindings.Rebind(controls::Index("b"), "ctrl");
}

const char* MenuControl(const State& s, const MenuKey& key) {
    return key.vk == VK_RETURN && s.place == Place::Title ? "start" : key.control;
}

// the place in the table of a key that does its work of the menus now
std::optional<size_t> InMenu(const State& s, int vk) {
    if (s.place == Place::Driving) return std::nullopt;
    for (size_t k = 0; k < kMenuKeyCount; k++)
        if (kMenuKeys[k].vk == vk && s.menu_key[k]) return k;
    return std::nullopt;
}

bool IsMouse(int vk) { return vk >= VK_LBUTTON && vk <= VK_XBUTTON2 && vk != VK_CANCEL; }

std::atomic<void*> g_window = nullptr;

// Windows' answer, asked at most once a millisecond: the game reads the controller many times a frame, each time with
// every key, and each question goes through the system
bool Pressed(int vk) {
    using Clock = std::chrono::steady_clock;
    struct Answer {
        Clock::time_point at{};
        bool down = false;
    };
    static thread_local std::array<Answer, 256> answers;
    Answer& a = answers[size_t(vk) & 0xFF];
    const auto now = Clock::now();
    if (now - a.at >= std::chrono::milliseconds(1)) a = {now, (GetAsyncKeyState(vk) & 0x8000) != 0};
    return a.down;
}

bool KeyDown(int vk) {
    if (script::KeyDown(vk)) return true;
    void* followed = g_window;
    HWND window = static_cast<HWND>(followed ? followed : app::Window());
    if (!Pressed(vk) || GetForegroundWindow() != window) return false;
    if (!IsMouse(vk)) return true;
    // a click beside the window goes to another one, and one on its frame moves it
    POINT at;
    RECT inside;
    return GetCursorPos(&at) && ScreenToClient(window, &at) && GetClientRect(window, &inside) && PtInRect(&inside, at);
}

}  // namespace

void SetPlace(Place place) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    if (s.place == place) return;
    s.place = place;
    // The press that opened a menu must not pick or leave there, nor one that closed it start something in the race.
    // Those to drive with count at once
    for (size_t k = 0; k < kMenuKeyCount; k++)
        s.spent[k] = (place != Place::Driving || kMenuKeys[k].always) && KeyDown(kMenuKeys[k].vk);
}

void Load(const void* settings) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    s.enabled = (*static_cast<const toml::table*>(settings))[kTable]["enabled"].value_or(true);
    s.gradual = (*static_cast<const toml::table*>(settings))[kTable][kGradual].value_or(false);
    s.bindings.Load(settings, kTable);
    const auto& saved = (*static_cast<const toml::table*>(settings))[kTable];
    if (saved.is_table() && saved[kKeysOf].value_or(1) < kLatestKeys) TakeNewDefaults(s.bindings);
}

void Save(void* settings) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    auto& t = *static_cast<toml::table*>(settings);
    t.insert_or_assign(kTable, toml::table{{"enabled", s.enabled}, {kGradual, s.gradual}, {kKeysOf, kLatestKeys}});
    s.bindings.Save(settings, kTable);
}

bool Apply(input::Pad& pad) {
    static constexpr size_t kLeft = controls::Index("left_stick_left"), kRight = controls::Index("left_stick_right");
    State& s = Get();
    std::lock_guard lock(s.lock);
    if (!s.enabled || pointer::PanelOpen()) return false;
    Resolve(s);
    pad.connected = true;
    if (typing::Active()) {
        // the keys write; only this one still speaks to the game, to leave the screen
        static constexpr size_t kLeave = controls::Index("b");
        s.typing = true;
        bool leave = KeyDown(VK_ESCAPE);
        if (leave) controls::Press(pad, kLeave);
        return typing::Used() || leave;
    }
    std::array<bool, controls::kCount> held{};
    bool any = false;
    if (KeyDown(VK_MENU) && KeyDown(VK_RETURN)) return false;  // Alt+Enter is Windows' own, for the full screen
    std::array<bool, kMenuKeyCount> menu_down{};
    for (size_t k = 0; k < kMenuKeyCount; k++) {
        menu_down[k] = KeyDown(kMenuKeys[k].vk);
        s.spent[k] &= menu_down[k];
    }
    auto down = [&, clicks = pointer::Claimed()](int vk) {
        for (size_t k = 0; k < kMenuKeyCount; k++)
            if (kMenuKeys[k].vk == vk && s.spent[k]) return false;
        return !(clicks && IsMouse(vk)) && !InMenu(s, vk) && KeyDown(vk);
    };
    for (size_t i = 0; i < controls::kCount; i++) held[i] = std::any_of(s.codes[i].begin(), s.codes[i].end(), down);
    for (size_t k = 0; k < kMenuKeyCount; k++)
        if (InMenu(s, kMenuKeys[k].vk) && menu_down[k] && !s.spent[k])
            held[controls::Index(MenuControl(s, kMenuKeys[k]))] = true;
    any = std::any_of(held.begin(), held.end(), [](bool h) { return h; });
    if (s.typing && any) return false;
    s.typing = false;
    float wheel = float(held[kRight]) - float(held[kLeft]);
    if (s.gradual) wheel = s.steering.Turn(wheel);
    if (wheel != 0) controls::Press(pad, wheel < 0 ? kLeft : kRight, std::abs(wheel));
    for (size_t i = 0; i < controls::kCount; i++)
        if (held[i] && i != kLeft && i != kRight) controls::Press(pad, i);
    return any;
}

std::vector<std::string> Keys(size_t control) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    return s.bindings.Names(control);
}

std::string MainKey(size_t control) {
    if (typing::Active())
        return control == controls::Index("a") ? "enter" : control == controls::Index("b") ? "escape" : std::string();
    State& s = Get();
    std::lock_guard lock(s.lock);
    Resolve(s);
    auto menu_name = [&](bool always) -> std::string {
        for (const MenuKey& key : kMenuKeys)
            if (key.always == always && InMenu(s, key.vk) && controls::Index(MenuControl(s, key)) == control)
                return key.name;
        return {};
    };
    if (std::string name = menu_name(true); !name.empty()) return name;
    for (const std::string& name : s.bindings.Names(control))
        if (!InMenu(s, KeyCode(name))) return name;
    return menu_name(false);
}

uint32_t Version() {
    State& s = Get();
    std::lock_guard lock(s.lock);
    return (s.bindings.Version() * 4 + uint32_t(s.place)) * 2 + typing::Active();
}

bool GradualSteering() {
    State& s = Get();
    std::lock_guard lock(s.lock);
    return s.gradual;
}

void SetGradualSteering(bool on) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    s.gradual = on;
}

void Rebind(size_t control, const std::string& key) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    s.bindings.Rebind(control, key);
}

void RestoreDefaults() {
    State& s = Get();
    std::lock_guard lock(s.lock);
    s.bindings.Restore();
}

void Follow(void* window) { g_window = window; }

std::string PressedKey() {
    for (const KeyName& k : KeyNames())
        if (KeyDown(k.vk)) return k.name;
    return {};
}

}  // namespace keyboard
