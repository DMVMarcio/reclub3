#include "input/pad_mapping.h"

#include <cstdlib>
#include <map>
#include <mutex>
#include <toml++/toml.hpp>

#include "core/input.h"
#include "core/log.h"

namespace pad_mapping {

namespace {

constexpr const char* kTable = "controllers";

struct State {
    std::mutex lock;
    std::map<std::string, std::string> kept;  // by model
};

State& Get() {
    static State s;
    return s;
}

std::string Part(const char* name, char kind, int index) {
    return std::string(name) + ":" + kind + std::to_string(index) + ",";
}

// The commonest orders of the buttons, counted over the 307 models SDL's list has for Windows. Each is a, b, x, y, the
// shoulders, the triggers, back, start and the sticks' clicks.
constexpr const char* kButtonNames[] = {
    "a",    "b",     "x",         "y",         "leftshoulder", "rightshoulder", "lefttrigger", "righttrigger",
    "back", "start", "leftstick", "rightstick"};
using Order = int[std::size(kButtonNames)];
constexpr Order kUsual = {1, 2, 0, 3, 4, 5, 6, 7, 8, 9, 10, 11};
constexpr Order kPhones = {0, 1, 3, 4, 6, 7, 8, 9, 10, 11, 13, 14};  // made for Android: 2, 5 and 12 stay unused
constexpr Order kAdapters = {2, 1, 3, 0, 6, 7, 4, 5, 8, 9, 10, 11};  // of PlayStation 1 and 2 controllers
constexpr uint16_t kAdapterVendors[] = {0x0810, 0x0E8F};

bool IsAdapter(const input::Device& d) {
    for (uint16_t vendor : kAdapterVendors)
        if (d.vendor == vendor) return true;
    return false;
}

std::string Guess(const input::Device& d) {
    const int buttons = int(d.buttons.size()), axes = int(d.axes.size());
    // some keyboards and mice call themselves controllers too
    if (d.wheel || buttons < 4 || (axes < 2 && d.hats.empty())) return {};
    const bool adapter = IsAdapter(d);
    const Order& order = adapter ? kAdapters : buttons >= 15 ? kPhones : kUsual;
    std::string out;
    for (size_t i = 0; i < std::size(kButtonNames); i++)
        if (order[i] < buttons) out += Part(kButtonNames[i], 'b', order[i]);
    if (!d.hats.empty()) out += "dpup:h0.1,dpright:h0.2,dpdown:h0.4,dpleft:h0.8,";
    if (axes >= 2) out += "leftx:a0,lefty:a1,";
    // Z and the last one, which is Rz; what is between them are triggers. One far off its middle at rest is no stick
    if (axes >= 4) {
        constexpr int kMiddle = 20000;
        int across = adapter ? 3 : 2, down = adapter ? 2 : axes == 4 ? 3 : axes == 5 ? 4 : 5;
        if (std::abs(d.axes[size_t(across)]) < kMiddle && std::abs(d.axes[size_t(down)]) < kMiddle)
            out += Part("rightx", 'a', across) + Part("righty", 'a', down);
    }
    return out;
}

}  // namespace

void Load(const void* settings) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    s.kept.clear();
    const auto& t = *static_cast<const toml::table*>(settings);
    if (const toml::table* kept = t[kTable].as_table())
        for (const auto& [model, mapping] : *kept)
            if (auto text = mapping.value<std::string>()) s.kept[std::string(model.str())] = *text;
}

void Save(void* settings) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    if (s.kept.empty()) return;
    toml::table kept;
    for (const auto& [model, mapping] : s.kept) kept.insert_or_assign(model, mapping);
    static_cast<toml::table*>(settings)->insert_or_assign(kTable, kept);
}

void Keep(const std::string& model, const std::string& mapping) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    s.kept[model] = mapping;
}

std::string For(const input::Device& device, bool used) {
    State& s = Get();
    {
        std::lock_guard lock(s.lock);
        if (auto found = s.kept.find(device.model); found != s.kept.end()) return found->second;
    }
    if (!used) return {};
    std::string guess = Guess(device);
    if (!guess.empty()) LOGR("input: %s is new, its buttons are guessed: %s", device.name.c_str(), guess.c_str());
    return guess;
}

}  // namespace pad_mapping
