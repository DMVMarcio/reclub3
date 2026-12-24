#include "input/rebind.h"

#include <mutex>
#include <string>

#include "app/app.h"
#include "input/controller.h"
#include "input/keyboard.h"

namespace rebind {

namespace {

enum class Phase {
    None,
    Waiting,    // for what opened this to be let go
    Listening,  // for the new key
    Releasing,  // it must not act as it is bound
};

struct State {
    std::mutex lock;
    Phase phase = Phase::None;
    Device device = Device::Keyboard;
    size_t control = 0;
};
State g_state;

bool Bind(const State& s, const std::string& key, const std::string& button) {
    if (key == "escape") return false;
    if (s.device == Device::Controller) {
        if (button.empty()) return false;
        controller::Rebind(s.control, button);
    } else {
        if (!button.empty()) return false;
        keyboard::Rebind(s.control, key);
    }
    return true;
}

}  // namespace

void Start(Device device, size_t control) {
    std::lock_guard lock(g_state.lock);
    if (g_state.phase != Phase::None) return;
    g_state.phase = Phase::Waiting;
    g_state.device = device;
    g_state.control = control;
}

bool Active() {
    std::lock_guard lock(g_state.lock);
    return g_state.phase != Phase::None;
}

bool Listening(Device device, size_t control) {
    std::lock_guard lock(g_state.lock);
    return (g_state.phase == Phase::Waiting || g_state.phase == Phase::Listening) && g_state.device == device &&
           g_state.control == control;
}

bool Poll(const input::Pad& pad) {
    std::unique_lock lock(g_state.lock);
    State& s = g_state;
    if (s.phase == Phase::None) return false;
    std::string key = keyboard::PressedKey(), button = controller::PressedButton(pad);
    bool nothing = key.empty() && button.empty();
    if (s.phase != Phase::Listening) {
        if (nothing) s.phase = s.phase == Phase::Waiting ? Phase::Listening : Phase::None;
        return true;
    }
    // a key says nothing about a controller, except the one that gives up
    if (nothing || (s.device == Device::Controller && button.empty() && key != "escape")) return true;
    s.phase = Phase::Releasing;
    bool bound = Bind(s, key, button);
    lock.unlock();
    if (bound) app::Save();
    return true;
}

}  // namespace rebind
