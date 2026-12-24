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
#include <utility>
#include <vector>

#include <toml++/toml.hpp>

#include "app/app.h"
#include "common/key_names.h"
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

enum class Phase {
    None,
    Waiting,    // for the keys that opened the capture to be let go
    Listening,  // for the new key
    Releasing,  // it must not act as it is bound
};

struct State {
    std::mutex lock;
    bool enabled = true;
    Phase phase = Phase::None;
    size_t captured = 0;  // the control
    bool ended = false;
    std::array<std::string, kControls.size()> text;
    std::array<std::vector<int>, kControls.size()> keys;
};

std::vector<std::string> Names(const std::string& text) {
    std::vector<std::string> names;
    std::stringstream list(text);
    for (std::string name; std::getline(list, name, ',');) {
        std::erase_if(name, [](char c) { return c == ' '; });
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (!name.empty()) names.push_back(name);
    }
    return names;
}

std::string Join(const std::vector<std::string>& names) {
    std::string text;
    for (const std::string& name : names) text += (text.empty() ? "" : ", ") + name;
    return text;
}

void Bind(State& s, size_t i, const std::string& text) {
    s.text[i] = text;
    s.keys[i].clear();
    for (const std::string& name : Names(text)) {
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
// seconds after the first poll, for 0.15 seconds or the length given. "30:key_g" presses the key G.
struct Step {
    double at, until;
    size_t control;
    int vk;  // of a key, 0 for a control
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
                if (id == kControls[i].id) out.push_back({at, at + length, i, 0});
            if (id.starts_with("key_"))
                if (int vk = KeyCode(id.substr(4))) out.push_back({at, at + length, 0, vk});
        }
        return out;
    }();
    return steps;
}

double ScriptTime() {
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

void RunScript(input::Pad& pad) {
    const std::vector<Step>& steps = Script();
    if (steps.empty()) return;
    double now = ScriptTime();
    pad.connected = true;
    for (const Step& s : steps)
        if (!s.vk && now >= s.at && now < s.until) Press(pad, kControls[s.control]);
}

bool KeyDown(int vk) {
    for (const Step& s : Script())
        if (s.vk == vk && ScriptTime() >= s.at && ScriptTime() < s.until) return true;
    return GetForegroundWindow() == static_cast<HWND>(app::Window()) && (GetAsyncKeyState(vk) & 0x8000);
}

// Rebinding

size_t ControlIndex(const std::string& id) {
    auto at = std::find_if(kControls.begin(), kControls.end(), [&](const Control& c) { return id == c.id; });
    return size_t(at - kControls.begin());
}

// a key that can be bound and is down, empty for none. Shift, Ctrl and Alt come as either side's
std::string PressedKey() {
    for (const KeyName& k : KeyNames())
        if (KeyDown(k.vk)) return k.name;
    return {};
}

bool ButtonDown(const input::Pad& pad) {
    constexpr uint8_t kPressed = 0x40;
    return pad.buttons ||
           std::any_of(std::begin(pad.analog), std::end(pad.analog), [](uint8_t v) { return v > kPressed; });
}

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

// The control gets the key alone. Another one that had it gets this one's old keys if it is left without any, so no
// control is ever lost, the menus' among them. Escape stays where it is: it is the key a capture cannot give back.
void Rebind(State& s, size_t control, const std::string& key) {
    const std::string kEscape = "escape";
    std::vector<std::string> old = Names(s.text[control]), now = {key};
    auto same = [&](const std::string& name) { return EitherSide(name) == EitherSide(key); };
    if (std::erase(old, kEscape)) now.push_back(kEscape);
    std::erase_if(old, same);
    for (size_t i = 0; i < kControls.size(); i++) {
        std::vector<std::string> names = Names(s.text[i]);
        if (i == control || !std::erase_if(names, same)) continue;
        if (names.empty()) names = old;
        if (!names.empty()) Bind(s, i, Join(names));
    }
    Bind(s, control, Join(now));
}

// one poll of a capture; the pad is still the controller's own
void PollCapture(State& s, const input::Pad& pad) {
    std::string key = PressedKey();
    bool button = ButtonDown(pad);
    if (s.phase != Phase::Listening) {
        if (!key.empty() || button) return;
        s.ended = s.phase == Phase::Releasing;
        s.phase = s.ended ? Phase::None : Phase::Listening;
        return;
    }
    if (key.empty() && !button) return;
    if (!button && key != "escape") Rebind(s, s.captured, key);
    s.phase = Phase::Releasing;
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
    if (s.phase != Phase::None) {
        PollCapture(s, pad);
        pad = input::Pad{.connected = pad.connected || s.enabled};
        return;
    }
    if (!s.enabled) return;
    pad.connected = true;
    for (size_t i = 0; i < kControls.size(); i++)
        for (int vk : s.keys[i])
            if (KeyDown(vk)) Press(pad, kControls[i]);
}

std::vector<std::string> Keys(const std::string& control) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    size_t i = ControlIndex(control);
    return i < kControls.size() ? Names(s.text[i]) : std::vector<std::string>{};
}

void Capture(const std::string& control) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    size_t i = ControlIndex(control);
    if (i == kControls.size() || s.phase != Phase::None) return;
    s.captured = i;
    s.phase = Phase::Waiting;
}

bool Capturing(const std::string& control) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    return (s.phase == Phase::Waiting || s.phase == Phase::Listening) && control == kControls[s.captured].id;
}

bool CaptureEnded() {
    State& s = Get();
    std::lock_guard lock(s.lock);
    return std::exchange(s.ended, false);
}

void RestoreDefaults() {
    State& s = Get();
    std::lock_guard lock(s.lock);
    for (size_t i = 0; i < kControls.size(); i++) Bind(s, i, kControls[i].defaults);
}

}  // namespace keyboard
