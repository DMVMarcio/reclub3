#include "input/pad_setup.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <map>
#include <optional>
#include <vector>

#include "app/app.h"
#include "core/input.h"
#include "core/log.h"
#include "input/pad_mapping.h"

namespace pad_setup {

namespace {

using Clock = std::chrono::steady_clock;

struct Step {
    const char* id;
    const char* target;  // in SDL's notation
    Way way = Way::Press;
};
constexpr Step kSteps[] = {{"a", "a"},
                           {"b", "b"},
                           {"x", "x"},
                           {"y", "y"},
                           {"white", "leftshoulder"},
                           {"black", "rightshoulder"},
                           {"left_trigger", "lefttrigger"},
                           {"right_trigger", "righttrigger"},
                           {"back", "back"},
                           {"start", "start"},
                           {"dpad_up", "dpup"},
                           {"dpad_down", "dpdown"},
                           {"dpad_left", "dpleft"},
                           {"dpad_right", "dpright"},
                           {"left_stick", "lefty", Way::Up},
                           {"left_stick", "leftx", Way::Right},
                           {"right_stick", "righty", Way::Up},
                           {"right_stick", "rightx", Way::Right},
                           {"left_thumb", "leftstick"},
                           {"right_thumb", "rightstick"}};
constexpr size_t kCount = std::size(kSteps);

constexpr int kMoved = 20000;                              // of an axis, from where it rests
constexpr auto kForAxis = std::chrono::milliseconds(250);  // some triggers are a button and, a little later, an axis

struct State {
    Phase phase = Phase::Off;
    std::map<uint32_t, input::Device> rest;  // every controller, as it was at the start
    uint32_t device = 0;
    std::string model, name;
    size_t step = 0;
    std::string found[kCount];  // empty for what was skipped
    bool let_go = false;        // waits for the last button to be let go
    std::optional<Clock::time_point> button_since;
};
State g;

std::string Number(size_t n) { return std::to_string(n); }

// "a2" for a whole axis, "+a2" for a half of it, "a2~" for one that goes the other way
std::string AxisOf(const input::Device& now, const input::Device& rest, Way way) {
    size_t farthest = 0;
    int from = 0, moved = 0;
    for (size_t i = 0; i < std::min(now.axes.size(), rest.axes.size()); i++) {
        int way_there = now.axes[i] - rest.axes[i];
        if (std::abs(way_there) > std::abs(moved)) farthest = i, from = rest.axes[i], moved = way_there;
    }
    if (std::abs(moved) < kMoved) return {};
    std::string axis = "a" + Number(farthest);
    if (way == Way::Up) return moved < 0 ? axis : axis + "~";
    if (way == Way::Right) return moved > 0 ? axis : axis + "~";
    if (std::abs(from) > kMoved) return from < 0 ? axis : axis + "~";  // rests at an end: a trigger
    return (moved > 0 ? "+" : "-") + axis;
}

std::string ButtonOf(const input::Device& now) {
    for (size_t i = 0; i < now.buttons.size(); i++)
        if (now.buttons[i]) return "b" + Number(i);
    for (size_t i = 0; i < now.hats.size(); i++)
        for (int bit : {1, 2, 4, 8})
            if (now.hats[i] == bit) return "h" + Number(i) + "." + Number(size_t(bit));
    return {};
}

bool AtRest(const input::Device& now, const input::Device& rest) {
    return ButtonOf(now).empty() && AxisOf(now, rest, Way::Press).empty();
}

// what is pressed for this step, empty while nothing is
std::string Pressed(const Step& step, const input::Device& now, const input::Device& rest) {
    std::string axis = AxisOf(now, rest, step.way);
    if (step.way != Way::Press) return axis;
    std::string button = ButtonOf(now);
    if (!std::string_view(step.id).ends_with("trigger")) return button.empty() ? axis : button;
    if (!axis.empty() || button.empty()) return axis;
    if (!g.button_since) g.button_since = Clock::now();
    return Clock::now() - *g.button_since < kForAxis ? std::string() : button;
}

void Finish() {
    std::string mapping;
    for (size_t i = 0; i < kCount; i++)
        if (!g.found[i].empty()) mapping += std::string(kSteps[i].target) + ":" + g.found[i] + ",";
    if (mapping.empty() || !input::Map(g.device, mapping)) return Stop();
    LOGR("input: %s was set up: %s", g.name.c_str(), mapping.c_str());
    pad_mapping::Keep(g.model, mapping);
    app::Save();
    g.phase = Phase::Done;
}

void Next() {
    g.let_go = true;
    g.button_since.reset();
    if (++g.step == kCount) Finish();
}

void Choose(const std::vector<input::Device>& devices) {
    for (const input::Device& d : devices) {
        // one plugged in since then rests as it is first seen
        const input::Device& rest = g.rest.try_emplace(d.id, d).first->second;
        for (size_t i = 0; i < d.buttons.size(); i++) {
            if (!d.buttons[i] || rest.buttons[i]) continue;
            g.phase = Phase::Asking;
            g.device = d.id;
            g.model = d.model;
            g.name = d.name;
            g.let_go = true;
            return;
        }
        // what chose the setup may have been a button of this one
        g.rest[d.id].buttons = d.buttons;
    }
}

void Ask(const std::vector<input::Device>& devices) {
    auto now = std::ranges::find(devices, g.device, &input::Device::id);
    if (now == devices.end()) return Start();  // unplugged
    const input::Device& rest = g.rest[g.device];
    if (g.let_go) {
        g.let_go = !AtRest(*now, rest);
        return;
    }
    std::string pressed = Pressed(kSteps[g.step], *now, rest);
    if (pressed.empty()) return;
    // one that has its place already is the last one again, or a slip
    if (std::ranges::count(g.found, pressed)) return;
    g.found[g.step] = pressed;
    Next();
}

}  // namespace

void Start() {
    g = State{.phase = Phase::Choosing};
    for (const input::Device& d : input::Devices()) g.rest[d.id] = d;
}

View Update() {
    if (g.phase == Phase::Choosing) Choose(input::Devices());
    if (g.phase == Phase::Asking) Ask(input::Devices());
    View v{.phase = g.phase, .name = g.name, .step = int(g.step), .steps = int(kCount)};
    if (g.phase == Phase::Asking) v.id = kSteps[g.step].id, v.way = kSteps[g.step].way;
    return v;
}

void Skip() {
    if (g.phase != Phase::Asking) return;
    g.found[g.step].clear();
    Next();
}

void Back() {
    if (g.phase != Phase::Asking || !g.step) return;
    g.found[--g.step].clear();
    g.button_since.reset();
}

void Stop() { g = State{}; }
bool Active() { return g.phase != Phase::Off; }

}  // namespace pad_setup
