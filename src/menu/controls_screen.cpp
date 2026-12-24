#include "menu/controls_screen.h"

#include <bitset>
#include <chrono>
#include <mutex>
#include <optional>
#include <string>

#include "app/app.h"
#include "app/panel.h"
#include "input/controller.h"
#include "input/keyboard.h"
#include "input/rebind.h"

using namespace controls_view;
using controls_layout::Box;
using controls_layout::Layout;
using controls_layout::Rect;
using rebind::Device;

namespace controls_screen {

namespace {

using Clock = std::chrono::steady_clock;
using Held = std::bitset<controls::kCount>;

enum class Phase {
    Closed,
    Open,
    Leaving,  // the game was told to go back, and its screen is still there
};

struct State {
    std::mutex lock;
    Phase phase = Phase::Closed;
    Place place = Place::Window;
    View view;
    bool device_known = false;       // the first time, by whether a controller is there
    bool drain = false;              // after closing, until the buttons are let go
    Clock::time_point back_until{};  // the game gets B, to leave its own screen
    Held held;
    Clock::time_point repeat;
    ImVec2 wall_size;          // what the wall's picture was laid out on
    std::optional<Quad> wall;  // its corners in the window
    float wall_edge = 0;
};
State g_state;

const Layout& LayoutOf(const State& s) {
    return s.place == Place::Wall ? controls_layout::OnWall() : controls_layout::OnWindow();
}

void Close(State& s, Phase phase) {
    s.phase = phase;
    s.view.part.reset();
    s.drain = true;
}

void Do(State& s, Command command) {
    View& v = s.view;
    const Box* box = v.selected == kDeviceRow ? nullptr : &LayoutOf(s).boxes[size_t(v.selected)];
    switch (command) {
        case Command::Select:
            if (!box)
                v.device = v.device == Device::Controller ? Device::Keyboard : Device::Controller;
            else if (IsStick(*box) && !v.part)
                v.part = 0;
            else
                rebind::Start(v.device, ControlsOf(*box)[size_t(v.part.value_or(0))]);
            break;
        case Command::Back:
            if (v.part) {
                v.part.reset();
                break;
            }
            Close(s, Phase::Leaving);
            s.back_until = Clock::now() + std::chrono::milliseconds(120);
            break;
        case Command::Reset:
            if (v.device == Device::Controller)
                controller::RestoreDefaults();
            else
                keyboard::RestoreDefaults();
            app::Save();
            break;
        case Command::Presets:
            Close(s, Phase::Closed);
            break;
    }
}

void Move(State& s, int dx, int dy) {
    View& v = s.view;
    const Layout& layout = LayoutOf(s);
    if (v.part) {
        int rows = int(ControlsOf(layout.boxes[size_t(v.selected)]).size());
        if (dy) v.part = app::panel::Wrap(*v.part, dy, rows);
    } else if (v.selected == kDeviceRow && dx) {
        Do(s, Command::Select);
    } else {
        v.selected = controls_layout::Next(layout, v.selected, dx, dy);
    }
}

Held HeldOn(const input::Pad& pad) {
    constexpr float kMeant = 0.6f;
    Held held;
    for (size_t i = 0; i < controls::kCount; i++) held[i] = controls::Amount(pad, i) > kMeant;
    return held;
}

// pressed now, or held long enough to repeat
Held Fresh(State& s, const Held& held) {
    constexpr auto kFirst = std::chrono::milliseconds(400), kNext = std::chrono::milliseconds(110);
    Held fresh = held & ~s.held;
    auto now = Clock::now();
    if (fresh.any()) {
        s.repeat = now + kFirst;
    } else if (held.any() && held == s.held && now >= s.repeat) {
        s.repeat = now + kNext;
        for (const char* id : {"dpad_up", "dpad_down", "dpad_left", "dpad_right", "left_stick_up", "left_stick_down",
                               "left_stick_left", "left_stick_right"})
            fresh[controls::Index(id)] = held[controls::Index(id)];
    }
    s.held = held;
    return fresh;
}

bool Inside(ImVec2 p, const Rect& r) { return p.x >= r.from.x && p.x < r.to.x && p.y >= r.from.y && p.y < r.to.y; }

// the pointer on the layout, wherever that is drawn
std::optional<ImVec2> Pointer(const State& s) {
    const ImGuiIO& io = ImGui::GetIO();
    ImVec2 on = io.MousePos, size = io.DisplaySize;
    if (s.place == Place::Wall) {
        if (!s.wall) return std::nullopt;
        ImVec2 part = OnRectangle(*s.wall, on);
        auto spread = [&](float t) { return s.wall_edge + t * (1 - 2 * s.wall_edge); };
        size = s.wall_size;
        on = {spread(part.x) * size.x, spread(part.y) * size.y};
    }
    return Canvas(nullptr, size, LayoutOf(s).canvas).From(on);
}

// the pointer picks what it moves over, a click acts on it
void Mouse(State& s) {
    const ImGuiIO& io = ImGui::GetIO();
    if (rebind::Active() || !ImGui::IsMousePosValid()) return;
    bool moved = io.MouseDelta.x || io.MouseDelta.y, clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    if (!moved && !clicked) return;
    std::optional<ImVec2> pointer = Pointer(s);
    if (!pointer) return;
    ImVec2 at = *pointer;
    const Layout& layout = LayoutOf(s);
    View& v = s.view;
    ImVec2 prompt = layout.prompts;
    for (const Prompt& p : kPrompts) {
        Rect area{{prompt.x, prompt.y - 30 * layout.text},
                  {prompt.x + layout.prompt_step - 20, prompt.y + 12 * layout.text}};
        if (clicked && Inside(at, area)) return Do(s, p.command);
        prompt.x += layout.prompt_step;
    }
    if (v.part) {
        const Rect& parts = layout.parts;
        if (!Inside(at, parts)) return;
        auto rows = float(ControlsOf(layout.boxes[size_t(v.selected)]).size());
        v.part = int((at.y - parts.from.y) / (parts.to.y - parts.from.y) * rows);
        if (clicked) Do(s, Command::Select);
        return;
    }
    std::optional<int> over;
    if (Inside(at, layout.device)) over = kDeviceRow;
    for (size_t i = 0; i < layout.boxes.size(); i++) {
        const Box& box = layout.boxes[i];
        if (Inside(at, {box.at, {box.at.x + box.width, box.at.y + layout.box_height}})) over = int(i);
    }
    if (!over) return;
    v.selected = *over;
    if (clicked) Do(s, Command::Select);
}

}  // namespace

void Open(const Actions& actions, Place place) {
    std::lock_guard lock(g_state.lock);
    State& s = g_state;
    s.phase = Phase::Open;
    s.place = place;
    s.wall.reset();
    s.view.actions = actions;
    if (!std::exchange(s.device_known, true))
        s.view.device = input::AnyController() ? Device::Controller : Device::Keyboard;
    s.view.selected = kDeviceRow;
    s.held.set();  // what opened it is still held
}

void Leave() {
    std::lock_guard lock(g_state.lock);
    if (g_state.phase == Phase::Open) Close(g_state, Phase::Closed);
    g_state.phase = Phase::Closed;
}

bool Covers() {
    std::lock_guard lock(g_state.lock);
    return g_state.phase != Phase::Closed;
}

void Pad(input::Pad& pad) {
    std::lock_guard lock(g_state.lock);
    State& s = g_state;
    if (s.phase != Phase::Open && !s.drain) return;
    Held held = HeldOn(pad);
    pad = input::Pad{.connected = pad.connected};
    if (s.phase != Phase::Open) {
        s.drain = held.any() || Clock::now() < s.back_until;
        if (Clock::now() < s.back_until) controls::Press(pad, controls::Index("b"));
        return;
    }
    Held fresh = Fresh(s, held);
    auto pressed = [&](const char* id) { return fresh[controls::Index(id)]; };
    int dx = int(pressed("dpad_right") || pressed("left_stick_right")) -
             int(pressed("dpad_left") || pressed("left_stick_left"));
    int dy =
        int(pressed("dpad_down") || pressed("left_stick_down")) - int(pressed("dpad_up") || pressed("left_stick_up"));
    if (dy)
        Move(s, 0, dy);
    else if (dx)
        Move(s, dx, 0);
    // Enter and Escape are both Start: here they do what they do everywhere else on a PC
    std::string key = pressed("start") ? keyboard::PressedKey() : "";
    if (pressed("a") || key == "enter")
        Do(s, Command::Select);
    else if (pressed("b") || key == "escape")
        Do(s, Command::Back);
    else if (pressed("x"))
        Do(s, Command::Reset);
    else if (pressed("y"))
        Do(s, Command::Presets);
}

void Draw() {
    std::lock_guard lock(g_state.lock);
    State& s = g_state;
    if (s.phase == Phase::Closed) return;
    ImGuiIO& io = ImGui::GetIO();
    if (!app::panel::IsOpen()) {
        io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
        if (s.phase == Phase::Open) Mouse(s);
    }
    if (s.phase == Phase::Closed || s.place == Place::Wall) return;
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    list->AddRectFilled({0, 0}, io.DisplaySize, IM_COL32(6, 6, 8, 255));
    const Layout& layout = LayoutOf(s);
    controls_view::Draw(Canvas(list, io.DisplaySize, layout.canvas), layout, s.view);
}

bool OnWall() {
    std::lock_guard lock(g_state.lock);
    return g_state.phase != Phase::Closed && g_state.place == Place::Wall;
}

void DrawOnWall(ImDrawList* list, ImVec2 size) {
    std::lock_guard lock(g_state.lock);
    State& s = g_state;
    s.wall_size = size;
    const Layout& layout = LayoutOf(s);
    controls_view::Draw(Canvas(list, size, layout.canvas), layout, s.view);
}

void PlaceOnWall(const Quad& seen, float edge) {
    std::lock_guard lock(g_state.lock);
    g_state.wall = seen;
    g_state.wall_edge = edge;
}

}  // namespace controls_screen
