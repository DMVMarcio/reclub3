#include "common/keyboard.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include <toml++/toml.hpp>

#include "app/app.h"
#include "core/input.h"
#include "core/log.h"

namespace keyboard {

namespace {

// Pad::buttons bits, then Pad::analog slots, then stick directions
enum Kind { Digital, Analog, Stick };
struct Control {
    const char* id;
    Kind kind;
    int index;  // bit, analog slot, or stick axis: lx ly rx ry
    int sign;   // of a stick direction
    const char* defaults;
};
constexpr std::array<Control, 24> kControls = {{
    {"dpad_up", Digital, 0, 0, "up"},
    {"dpad_down", Digital, 1, 0, "down"},
    {"dpad_left", Digital, 2, 0, "left"},
    {"dpad_right", Digital, 3, 0, "right"},
    {"start", Digital, 4, 0, "enter, escape"},
    {"back", Digital, 5, 0, "tab"},
    {"left_thumb", Digital, 6, 0, "f"},
    {"right_thumb", Digital, 7, 0, "r"},
    {"a", Analog, 0, 0, "space"},
    {"b", Analog, 1, 0, "backspace"},
    {"x", Analog, 2, 0, "e"},
    {"y", Analog, 3, 0, "q"},
    {"black", Analog, 4, 0, "ctrl"},
    {"white", Analog, 5, 0, "shift"},
    {"left_trigger", Analog, 6, 0, "s"},
    {"right_trigger", Analog, 7, 0, "w"},
    {"left_stick_left", Stick, 0, -1, "a"},
    {"left_stick_right", Stick, 0, 1, "d"},
    {"left_stick_up", Stick, 1, 1, "num8"},
    {"left_stick_down", Stick, 1, -1, "num2"},
    {"right_stick_left", Stick, 2, -1, "j"},
    {"right_stick_right", Stick, 2, 1, "l"},
    {"right_stick_up", Stick, 3, 1, "i"},
    {"right_stick_down", Stick, 3, -1, "k"},
}};

struct KeyName {
    const char* name;
    int vk;
};
constexpr KeyName kKeyNames[] = {
    {"up", VK_UP},         {"down", VK_DOWN},      {"left", VK_LEFT},       {"right", VK_RIGHT},
    {"enter", VK_RETURN},  {"escape", VK_ESCAPE},  {"space", VK_SPACE},     {"tab", VK_TAB},
    {"shift", VK_SHIFT},   {"ctrl", VK_CONTROL},   {"alt", VK_MENU},        {"lshift", VK_LSHIFT},
    {"rshift", VK_RSHIFT}, {"lctrl", VK_LCONTROL}, {"rctrl", VK_RCONTROL},  {"insert", VK_INSERT},
    {"delete", VK_DELETE}, {"home", VK_HOME},      {"end", VK_END},         {"pageup", VK_PRIOR},
    {"pagedown", VK_NEXT}, {"backspace", VK_BACK}, {"comma", VK_OEM_COMMA}, {"period", VK_OEM_PERIOD},
};

struct State {
    std::mutex lock;
    bool enabled = true;
    std::array<std::string, kControls.size()> text;
    std::array<std::vector<int>, kControls.size()> keys;
};

int KeyCode(const std::string& name) {
    if (name.size() == 1) {
        char c = name[0];
        if (c >= 'a' && c <= 'z') return c - 'a' + 'A';
        if (c >= '0' && c <= '9') return c;
    }
    if (name.size() == 4 && name.starts_with("num") && name[3] >= '0' && name[3] <= '9')
        return VK_NUMPAD0 + (name[3] - '0');
    for (const KeyName& k : kKeyNames)
        if (name == k.name) return k.vk;
    return 0;
}

void Bind(State& s, size_t i, const std::string& text) {
    s.text[i] = text;
    s.keys[i].clear();
    std::stringstream list(text);
    for (std::string name; std::getline(list, name, ',');) {
        std::erase_if(name, [](char c) { return c == ' '; });
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (name.empty()) continue;
        if (int vk = KeyCode(name))
            s.keys[i].push_back(vk);
        else
            LOGR("keyboard: %s has an unknown key, %s", kControls[i].id, name.c_str());
    }
}

State& Get() {
    static State s;
    static const bool ready = [] {
        for (size_t i = 0; i < kControls.size(); i++) Bind(s, i, kControls[i].defaults);
        return true;
    }();
    (void)ready;
    return s;
}

void Press(input::Pad& pad, const Control& c) {
    if (c.kind == Digital) {
        pad.buttons |= uint16_t(1u << c.index);
    } else if (c.kind == Analog) {
        pad.analog[c.index] = 0xFF;
    } else {
        int16_t* axes[] = {&pad.lx, &pad.ly, &pad.rx, &pad.ry};
        *axes[c.index] = c.sign > 0 ? 32767 : -32768;
    }
}

// Test runs without anyone at the keys: MC3_INPUT="12:start 14.5:a 20:right_trigger:5" presses a control at that many
// seconds after the first poll, for 0.15 seconds or the length given.
struct Step {
    double at, until;
    size_t control;
};
const std::vector<Step>& Script() {
    static const std::vector<Step> steps = [] {
        std::vector<Step> out;
        const char* text = std::getenv("MC3_INPUT");
        std::stringstream list(text ? text : "");
        for (std::string item; list >> item;) {
            size_t a = item.find(':'), b = item.find(':', a + 1);
            if (a == std::string::npos) continue;
            std::string id = item.substr(a + 1, b == std::string::npos ? b : b - a - 1);
            double at = std::atof(item.c_str()),
                   length = b == std::string::npos ? 0.15 : std::atof(item.c_str() + b + 1);
            for (size_t i = 0; i < kControls.size(); i++)
                if (id == kControls[i].id) out.push_back({at, at + length, i});
        }
        return out;
    }();
    return steps;
}

void RunScript(input::Pad& pad) {
    const std::vector<Step>& steps = Script();
    if (steps.empty()) return;
    static const auto start = std::chrono::steady_clock::now();
    double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    pad.connected = true;
    for (const Step& s : steps)
        if (now >= s.at && now < s.until) Press(pad, kControls[s.control]);
}

}  // namespace

void Load(const void* table) {
    const auto& t = *static_cast<const toml::table*>(table);
    State& s = Get();
    std::lock_guard lock(s.lock);
    s.enabled = t["keyboard"]["enabled"].value_or(true);
    for (size_t i = 0; i < kControls.size(); i++)
        if (auto text = t["keyboard"][kControls[i].id].value<std::string>()) Bind(s, i, *text);
}

void Save(void* table) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    toml::table keys{{"enabled", s.enabled}};
    for (size_t i = 0; i < kControls.size(); i++) keys.insert_or_assign(kControls[i].id, s.text[i]);
    static_cast<toml::table*>(table)->insert_or_assign("keyboard", std::move(keys));
}

void Apply(int port, input::Pad& pad) {
    if (port != 0) return;
    RunScript(pad);
    State& s = Get();
    std::lock_guard lock(s.lock);
    if (!s.enabled) return;
    pad.connected = true;
    if (GetForegroundWindow() != static_cast<HWND>(app::Window())) return;
    for (size_t i = 0; i < kControls.size(); i++)
        for (int vk : s.keys[i])
            if (GetAsyncKeyState(vk) & 0x8000) Press(pad, kControls[i]);
}

}  // namespace keyboard
