#include "launcher/script.h"

#include <chrono>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace launcher::script {

namespace {

struct Step {
    double at = 0;
    ImVec2 place;
    bool click = false, play = false;
    float dpi = 0, wheel = 0;
    std::string drop;
    int done = 0;  // pointed, pressed, let go: a frame each
};

const char* Text() {
    static const char* text = std::getenv("MC3_LAUNCHER");
    return text ? text : "";
}

std::vector<Step>& Steps() {
    static std::vector<Step> steps = [] {
        std::vector<Step> out;
        std::stringstream list(Text());
        for (std::string item; list >> item;) {
            Step s;
            size_t colon = item.find(':');
            if (colon == item.npos) continue;
            s.at = std::atof(item.c_str());
            s.play = item.ends_with(":play");
            if (item.ends_with(":dpi")) s.dpi = float(std::atof(item.c_str() + colon + 1));
            if (item.ends_with(":wheel")) s.wheel = float(std::atof(item.c_str() + colon + 1));
            if (item.ends_with(":drop")) s.drop = item.substr(colon + 1, item.size() - colon - 6);
            s.click = !s.play && !s.dpi && !s.wheel && s.drop.empty() && !item.ends_with(":hover");
            size_t comma = item.find(',', colon);
            if (s.drop.empty() && comma != item.npos)
                s.place = {float(std::atof(item.c_str() + colon + 1)), float(std::atof(item.c_str() + comma + 1))};
            out.push_back(s);
        }
        return out;
    }();
    return steps;
}

double Now() {
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

}  // namespace

bool Running() { return *Text() && !LeftOut(); }
bool LeftOut() { return std::string(Text()) == "0"; }

float Dpi() {
    for (Step& s : Steps())
        if (s.dpi && !s.done && Now() >= s.at) {
            s.done = 3;
            return s.dpi;
        }
    return 0;
}

std::vector<std::filesystem::path> Dropped() {
    std::vector<std::filesystem::path> out;
    for (Step& s : Steps())
        if (!s.drop.empty() && !s.done && Now() >= s.at) {
            s.done = 3;
            out.emplace_back(s.drop);
        }
    return out;
}

bool Feed(float scale) {
    double now = Now();
    ImGuiIO& io = ImGui::GetIO();
    for (Step& s : Steps()) {
        if (now < s.at || s.done > 2 || s.dpi || !s.drop.empty()) continue;
        s.done++;
        if (s.play) return true;
        if (s.wheel) {
            if (s.done == 1) io.AddMouseWheelEvent(0, s.wheel);
            continue;
        }
        if (s.done == 1) io.AddMousePosEvent(s.place.x * scale, s.place.y * scale);
        if (s.click && s.done > 1) io.AddMouseButtonEvent(0, s.done == 2);
        return false;  // one at a time
    }
    return false;
}

}  // namespace launcher::script
