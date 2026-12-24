#include "input/controller.h"

#include <mutex>

#include "input/bindings.h"

namespace controller {

namespace {

constexpr const char* kTable = "controller";

Bindings::Texts Itself() {
    Bindings::Texts texts;
    for (size_t i = 0; i < controls::kCount; i++) texts[i] = controls::kAll[i].id;
    return texts;
}

struct State {
    std::mutex lock;
    Bindings bindings{Itself(), [](const std::string& a, const std::string& b) { return a == b; }, ""};
};

State& Get() {
    static State s;
    return s;
}

}  // namespace

void Load(const void* settings) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    s.bindings.Load(settings, kTable);
}

void Save(void* settings) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    s.bindings.Save(settings, kTable);
}

void Apply(input::Pad& pad) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    if (s.bindings.Default()) return;
    input::Pad out{.connected = pad.connected};
    for (size_t i = 0; i < controls::kCount; i++)
        for (const std::string& name : s.bindings.Names(i))
            if (size_t from = controls::Index(name); from < controls::kCount)
                controls::Press(out, i, controls::Amount(pad, from));
    pad = out;
}

std::vector<std::string> Buttons(size_t control) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    return s.bindings.Names(control);
}

void Rebind(size_t control, const std::string& button) {
    State& s = Get();
    std::lock_guard lock(s.lock);
    s.bindings.Rebind(control, button);
}

void RestoreDefaults() {
    State& s = Get();
    std::lock_guard lock(s.lock);
    s.bindings.Restore();
}

std::string PressedButton(const input::Pad& pad) {
    constexpr float kMeant = 0.6f;  // past a stick at rest and a finger on a trigger
    for (size_t i = 0; i < controls::kCount; i++)
        if (controls::Amount(pad, i) > kMeant) return controls::kAll[i].id;
    return {};
}

}  // namespace controller
