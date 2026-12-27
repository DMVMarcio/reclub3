#include "input/script.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "core/log.h"
#include "input/controls.h"
#include "input/key_names.h"
#include "input/look.h"
#include "input/pointer.h"
#include "input/typing.h"

namespace script {

namespace {

struct Step {
    Place from;
    double at, until;
    size_t control;
    int vk;  // of a key, 0 for a control
    std::u16string text;
    bool typed = false;
    float right = 0, up = 0;                         // the mouse's way
    double moved = 0;                                // how much of it is done, to 1
    std::optional<std::pair<float, float>> point{};  // where the pointer goes
    std::optional<pointer::Button> click{};
    int wheel = 0;
    bool pointed = false;
};

// when each place was reached, in seconds since the first poll, below 0 before that
std::atomic<double> g_reached[kPlaces] = {0, -1, -1};

// the script's clock: by the frame while it hurries, else so far ahead of the real one
std::atomic<double> g_frames = 0, g_ahead = 0;
std::atomic<bool> g_by_frames = false;

double Real() {
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

double Now() { return g_by_frames ? double(g_frames) : Real() + g_ahead; }

// what to press on a screen
struct Rule {
    uint32_t screen;
    std::vector<size_t> controls;
};
std::vector<Rule> g_rules;
std::atomic<uint32_t> g_screen = 0;
std::atomic<double> g_shown = 0;  // since when

void AddRule(const std::string& item, size_t colon) {
    Rule rule{uint32_t(std::atoi(item.c_str() + 1)), {}};
    std::stringstream list(item.substr(colon + 1));
    for (std::string id; std::getline(list, id, ',');)
        if (size_t control = controls::Index(id); control < controls::kCount) rule.controls.push_back(control);
    if (!rule.controls.empty()) g_rules.push_back(std::move(rule));
}

void Follow(input::Pad& pad) {
    constexpr double kSettles = 0.6, kEach = 0.45, kHeld = 0.12, kAgain = 1.2;  // seconds
    if (g_reached[kCity] >= 0) return;
    for (const Rule& r : g_rules) {
        double since = Now() - g_shown - kSettles, whole = double(r.controls.size()) * kEach;
        if (r.screen != g_screen || since < 0) continue;
        since = std::fmod(since, whole + kAgain);
        if (since < whole && std::fmod(since, kEach) < kHeld) controls::Press(pad, r.controls[size_t(since / kEach)]);
    }
}

// takes "menu+" or "city+" off the front of a step
Place TakePlace(std::string& item) {
    Place place = item.starts_with("menu+") ? kMenu : item.starts_with("city+") ? kCity : kStart;
    if (place != kStart) item.erase(0, 5);
    return place;
}

std::vector<Step>& Steps() {
    static std::vector<Step> steps = [] {
        std::vector<Step> out;
        const char* text = std::getenv("MC3_INPUT");
        std::stringstream list(text ? text : "");
        for (std::string item; list >> item;) {
            Place from = TakePlace(item);
            size_t a = item.find(':'), b = item.find(':', a + 1);
            if (a == std::string::npos) continue;
            if (item[0] == '@') {
                AddRule(item, a);
                continue;
            }
            std::string id = item.substr(a + 1, b == std::string::npos ? b : b - a - 1);
            double at = std::atof(item.c_str()),
                   length = b == std::string::npos ? 0.15 : std::atof(item.c_str() + b + 1);
            if (id.starts_with("type_")) {
                out.push_back({from, at, at + length, controls::kCount, 0, {id.begin() + 5, id.end()}});
                continue;
            }
            if (id.starts_with("look_")) {
                Step step{from, at, at + length, controls::kCount, 0, {}};
                step.right = float(std::atof(id.c_str() + 5));
                step.up = float(std::atof(id.c_str() + std::min(id.find('_', 5), id.size() - 1) + 1));
                out.push_back(step);
                continue;
            }
            if (id.starts_with("wheel_")) {
                Step step{from, at, at + length, controls::kCount, 0, {}};
                step.wheel = std::atoi(id.c_str() + 6);
                out.push_back(step);
                continue;
            }
            bool point = id.starts_with("point_"), click = id.starts_with("click_"), back = id.starts_with("back_");
            if (point || click || back) {
                size_t x = id.find('_') + 1, y = std::min(id.find('_', x), id.size() - 1) + 1;
                Step step{from, at, at + length, controls::kCount, 0, {}};
                step.point.emplace(float(std::atof(id.c_str() + x)) / 100, float(std::atof(id.c_str() + y)) / 100);
                if (!point) step.click = click ? pointer::kLeft : pointer::kRight;
                out.push_back(step);
                continue;
            }
            size_t control = controls::Index(id);
            int vk = id.starts_with("key_") ? keyboard::KeyCode(id.substr(4)) : 0;
            if (vk || control < controls::kCount) out.push_back({from, at, at + length, control, vk, {}});
        }
        return out;
    }();
    return steps;
}

bool Held(const Step& s) {
    double reached = g_reached[s.from], now = Now() - reached;
    return reached >= 0 && now >= s.at && now < s.until;
}

}  // namespace

void Press(input::Pad& pad) {
    if (Steps().empty() && g_rules.empty()) return;
    pad.connected = true;
    Follow(pad);
    for (Step& s : Steps()) {
        if (!Held(s)) continue;
        if (!s.text.empty() && !std::exchange(s.typed, true)) typing::Type(s.text);
        if (s.right || s.up) {
            double done = std::min((Now() - g_reached[s.from] - s.at) / (s.until - s.at), 1.0), part = done - s.moved;
            look::Move(float(s.right * part), float(s.up * part));
            s.moved = done;
        }
        if (s.point && !std::exchange(s.pointed, true)) {
            pointer::MoveTo(s.point->first, s.point->second);
            if (s.click) pointer::Click(*s.click);
        }
        if (s.wheel) pointer::Turn(std::exchange(s.wheel, 0));
        if (s.control < controls::kCount) controls::Press(pad, s.control);
    }
}

bool KeyDown(int vk) {
    for (const Step& s : Steps())
        if (s.vk == vk && Held(s)) return true;
    return false;
}

void Reached(Place place) {
    if (g_reached[place] >= 0) return;
    g_reached[place] = Now();
    if (StartsAtMenu()) LOGR("script: %s after %.1f s", place == kMenu ? "the menu" : "the city", Real());
}

bool StartsAtMenu() {
    static const bool from_menu =
        std::any_of(Steps().begin(), Steps().end(), [](const Step& s) { return s.from != kStart; }) || !g_rules.empty();
    return from_menu;
}

double InCity() { return g_reached[kCity] < 0 ? -1 : Now() - g_reached[kCity]; }

void Screen(uint32_t id) {
    if (g_screen == id) return;
    g_shown = Now();
    g_screen = id;
    if (StartsAtMenu()) LOGR("script: screen %u after %.1f s", id, Real());
}

bool Hurries() {
    static const bool wanted = [] {
        const char* hurry = std::getenv("MC3_HURRY");
        return StartsAtMenu() && !(hurry && *hurry == '0');
    }();
    static const bool to_city =
        std::any_of(Steps().begin(), Steps().end(), [](const Step& s) { return s.from == kCity; }) || !g_rules.empty();
    if (!wanted || g_reached[kCity] >= 0) return false;
    // one that stays in the menus hurries until its last press
    return to_city || g_reached[kMenu] < 0 ||
           std::any_of(
               Steps().begin(), Steps().end(),
               [](const Step& s) { return s.from == kMenu && Now() - g_reached[kMenu] < s.until; });
}

void Frame(float seconds) {
    const double now = Now();
    if (Hurries()) {
        g_frames = now + seconds;
        g_by_frames = true;
    } else if (g_by_frames.exchange(false)) {
        g_ahead = now - Real();
    }
}

}  // namespace script
