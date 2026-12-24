#include "input/keyboard.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <mutex>
#include <toml++/toml.hpp>

#include "app/app.h"
#include "core/log.h"
#include "input/bindings.h"
#include "input/key_names.h"
#include "input/script.h"

namespace keyboard {

namespace {

constexpr const char* kTable = "keyboard";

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

bool KeyDown(int vk) {
    if (script::KeyDown(vk)) return true;
    HWND window = static_cast<HWND>(app::Window());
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
    s.bindings.Load(settings, kTable);
}

void Save(void* settings) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    auto& t = *static_cast<toml::table*>(settings);
    t.insert_or_assign(kTable, toml::table{{"enabled", s.enabled}});
    s.bindings.Save(settings, kTable);
}

void Apply(input::Pad& pad) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    if (!s.enabled) return;
    Resolve(s);
    pad.connected = true;
    for (size_t i = 0; i < controls::kCount; i++)
        for (int vk : s.codes[i])
            if (KeyDown(vk)) controls::Press(pad, i);
}

std::vector<std::string> Keys(size_t control) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    return s.bindings.Names(control);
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

std::string PressedKey() {
    for (const KeyName& k : KeyNames())
        if (KeyDown(k.vk)) return k.name;
    return {};
}

}  // namespace keyboard
