#include "input/script.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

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

double Now() {
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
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
    if (Steps().empty()) return;
    pad.connected = true;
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
    if (g_reached[place] < 0) g_reached[place] = Now();
}

bool StartsAtMenu() {
    static const bool from_menu =
        std::any_of(Steps().begin(), Steps().end(), [](const Step& s) { return s.from != kStart; });
    return from_menu;
}

}  // namespace script
