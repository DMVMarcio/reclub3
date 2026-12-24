#include "input/script.h"

#include <chrono>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

#include "input/controls.h"
#include "input/key_names.h"

namespace script {

namespace {

struct Step {
    double at, until;
    size_t control;
    int vk;  // of a key, 0 for a control
};

const std::vector<Step>& Steps() {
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
            size_t control = controls::Index(id);
            int vk = id.starts_with("key_") ? keyboard::KeyCode(id.substr(4)) : 0;
            if (vk || control < controls::kCount) out.push_back({at, at + length, control, vk});
        }
        return out;
    }();
    return steps;
}

bool Held(const Step& s) {
    static const auto start = std::chrono::steady_clock::now();
    double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    return now >= s.at && now < s.until;
}

}  // namespace

void Press(input::Pad& pad) {
    if (Steps().empty()) return;
    pad.connected = true;
    for (const Step& s : Steps())
        if (!s.vk && Held(s)) controls::Press(pad, s.control);
}

bool KeyDown(int vk) {
    for (const Step& s : Steps())
        if (s.vk == vk && Held(s)) return true;
    return false;
}

}  // namespace script
