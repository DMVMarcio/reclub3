#include "input/keyboard.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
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

struct State {
    std::mutex lock;
    bool enabled = true;
    bool gradual = true;  // steering
    KeySteering steering;
    // in the order of controls::kAll. Escape stays with its control: it is the key a rebinding cannot give back
    Bindings bindings{{"up",  "down", "left", "right", "enter, escape",
                       "tab", "f",    "r",    "space", "backspace",
                       "e",   "q",    "ctrl", "shift", "s",
                       "w",   "a",    "d",    "num8",  "num2",
                       "j",   "l",    "i",    "k"},
                      [](const std::string& a, const std::string& b) { return EitherSide(a) == EitherSide(b); },
                      "escape"};
    std::array<std::vector<int>, controls::kCount> codes;  // of the bindings of this version
    uint32_t version = 0;
    bool typing = false;  // a text, and until the last key of it is let go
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
}

bool IsMouse(int vk) { return vk >= VK_LBUTTON && vk <= VK_XBUTTON2 && vk != VK_CANCEL; }

std::atomic<void*> g_window = nullptr;

bool KeyDown(int vk) {
    if (script::KeyDown(vk)) return true;
    void* followed = g_window;
    HWND window = static_cast<HWND>(followed ? followed : app::Window());
    if (!(GetAsyncKeyState(vk) & 0x8000) || GetForegroundWindow() != window) return false;
    if (!IsMouse(vk)) return true;
    // a click beside the window goes to another one, and one on its frame moves it
    POINT at;
    RECT inside;
    return GetCursorPos(&at) && ScreenToClient(window, &at) && GetClientRect(window, &inside) && PtInRect(&inside, at);
}

}  // namespace

void Load(const void* settings) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    s.enabled = (*static_cast<const toml::table*>(settings))[kTable]["enabled"].value_or(true);
    s.gradual = (*static_cast<const toml::table*>(settings))[kTable][kGradual].value_or(true);
    s.bindings.Load(settings, kTable);
}

void Save(void* settings) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    auto& t = *static_cast<toml::table*>(settings);
    t.insert_or_assign(kTable, toml::table{{"enabled", s.enabled}, {kGradual, s.gradual}});
    s.bindings.Save(settings, kTable);
}

bool Apply(input::Pad& pad) {
    static constexpr size_t kLeft = controls::Index("left_stick_left"), kRight = controls::Index("left_stick_right");
    State& s = Get();
    std::lock_guard lock(s.lock);
    if (!s.enabled) return false;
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
    auto down = [clicks = pointer::Claimed()](int vk) { return !(clicks && IsMouse(vk)) && KeyDown(vk); };
    for (size_t i = 0; i < controls::kCount; i++) {
        held[i] = std::any_of(s.codes[i].begin(), s.codes[i].end(), down);
        any |= held[i];
    }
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
    std::vector<std::string> keys = Keys(control);
    return keys.empty() ? std::string() : keys.front();
}

uint32_t Version() {
    State& s = Get();
    std::lock_guard lock(s.lock);
    return s.bindings.Version() * 2 + typing::Active();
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
