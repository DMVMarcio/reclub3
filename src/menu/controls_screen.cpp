#include "menu/controls_screen.h"

#include <algorithm>
#include <bitset>
#include <chrono>
#include <mutex>
#include <optional>

#include "app/app.h"
#include "app/panel.h"
#include "input/controller.h"
#include "input/keyboard.h"
#include "input/rebind.h"
#include "menu/button_label.h"
#include "menu/canvas.h"
#include "menu/controls_layout.h"
#include "menu/game_font.h"
#include "menu/gamepad_art.h"
#include "menu/menu_text.h"

using controls_layout::Box;
using controls_layout::Boxes;
using controls_layout::kBoxHeight;
using game_font::Face;
using menu_text::Translate;
using rebind::Device;

namespace controls_screen {

namespace {

using Clock = std::chrono::steady_clock;
using Held = std::bitset<controls::kCount>;

constexpr int kDeviceRow = -1;
constexpr const char* kStickParts[] = {"_up", "_down", "_left", "_right"};

enum class Command { Select, Back, Reset, Presets };

struct State {
    std::mutex lock;
    bool open = false;
    From from = From::Options;
    Actions actions;
    Clock::time_point opened;
    std::optional<Device> device;
    int selected = kDeviceRow;  // a box, or the device's row
    std::optional<int> part;    // the row in the list of a stick, while it is open
    bool presets_asked = false;
    bool drain = false;              // after closing, until the buttons are let go
    Clock::time_point back_until{};  // the game gets B, to leave the screen behind this one
    Held held;
    Clock::time_point repeat;
};
State g_state;

bool IsStick(const Box& box) { return std::string_view(box.id).ends_with("_stick"); }

// the controls of a box: one, or a stick's four directions and its click
std::vector<size_t> ControlsOf(const Box& box) {
    if (!IsStick(box)) return {controls::Index(box.id)};
    std::vector<size_t> all;
    for (const char* part : kStickParts) all.push_back(controls::Index(std::string(box.id) + part));
    all.push_back(controls::Index(std::string(box.id) == "left_stick" ? "left_thumb" : "right_thumb"));
    return all;
}

void Close(State& s) {
    s.open = false;
    s.part.reset();
    s.drain = true;
}

void Do(State& s, Command command) {
    const Box* box = s.selected == kDeviceRow ? nullptr : &Boxes()[size_t(s.selected)];
    switch (command) {
        case Command::Select:
            if (!box)
                s.device = *s.device == Device::Controller ? Device::Keyboard : Device::Controller;
            else if (IsStick(*box) && !s.part)
                s.part = 0;
            else
                rebind::Start(*s.device, ControlsOf(*box)[size_t(s.part.value_or(0))]);
            break;
        case Command::Back:
            if (s.part) {
                s.part.reset();
                break;
            }
            Close(s);
            if (s.from == From::Presets) s.back_until = Clock::now() + std::chrono::milliseconds(120);
            break;
        case Command::Reset:
            if (*s.device == Device::Controller)
                controller::RestoreDefaults();
            else
                keyboard::RestoreDefaults();
            app::Save();
            break;
        case Command::Presets:
            Close(s);
            s.presets_asked = true;
            break;
    }
}

void Move(State& s, int dx, int dy) {
    if (s.part) {
        if (dy) s.part = app::panel::Wrap(*s.part, dy, int(std::size(kStickParts)) + 1);
    } else if (s.selected == kDeviceRow && dx) {
        Do(s, Command::Select);
    } else {
        s.selected = controls_layout::Next(s.selected, dx, dy);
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

// Drawing

constexpr ImU32 kWhite = IM_COL32(224, 224, 218, 255), kGray = IM_COL32(150, 150, 146, 255);
constexpr ImU32 kOrange = IM_COL32(236, 160, 32, 255);  // the game's for the row it is on

std::u16string Bound(Device device, size_t control) {
    if (rebind::Listening(device, control))
        return Translate(device == Device::Controller ? "PRESS A BUTTON" : "PRESS A KEY");
    std::u16string text;
    for (const std::string& name :
         device == Device::Controller ? controller::Buttons(control) : keyboard::Keys(control))
        text += (text.empty() ? u"" : u", ") +
                (device == Device::Controller ? button_label::Controller(name) : button_label::Key(name));
    return text;
}

// a stick's four directions in one line; its own name when it moves itself
std::u16string BoundToStick(Device device, const Box& box) {
    std::u16string text;
    bool itself = device == Device::Controller;
    for (const char* part : kStickParts) {
        std::string id = std::string(box.id) + part;
        size_t control = controls::Index(id);
        text += (text.empty() ? u"" : u", ") + Bound(device, control);
        itself = itself && controller::Buttons(control) == std::vector<std::string>{id};
    }
    return itself ? Translate(box.id) : text;
}

std::u16string Caption(const State& s, const Box& box) {
    size_t control = ControlsOf(box).front();
    if (IsStick(box)) control = controls::Index(std::string(box.id) + "_left");  // steering is from left to right
    return s.actions[control].empty() ? Translate(box.id) : s.actions[control];
}

std::u16string Capitals(std::u16string text) {
    for (char16_t& c : text)
        if ((c >= u'a' && c <= u'z') || (c >= u'à' && c <= u'ü')) c = char16_t(c - 0x20);
    return text;
}

void DrawTitle(const Canvas& canvas) {
    constexpr float kFrom = 34, kTo = 1246, kTop = 26, kLow = 82, kSquare = 14;
    canvas.Fill({kFrom, kTop}, {kFrom + 56, kLow}, IM_COL32(128, 132, 128, 255));
    canvas.Fill({kFrom + 60, kTop}, {kTo, kLow}, IM_COL32(112, 6, 8, 255));
    // the squares of the game's own title bars
    for (int x = 0; float(x + 1) * kSquare <= kTo - kFrom - 60; x++)
        for (int y = 0; y < 4; y++)
            if ((x * 7 + y * 13 + x * y * 5) % 9 < 2 && x > 20)
                canvas.Fill({kFrom + 61 + float(x) * kSquare, kTop + 1 + float(y) * kSquare},
                            {kFrom + 59 + float(x + 1) * kSquare, kTop - 1 + float(y + 1) * kSquare},
                            IM_COL32(176, 28, 26, 150));
    canvas.Fill({kFrom, kLow}, {kTo, kLow + 3}, IM_COL32(190, 190, 186, 255));
    canvas.Text(Face::Title, {kFrom + 76, kLow - 13}, 1.35f, IM_COL32(230, 230, 224, 255),
                Capitals(Translate("CONTROLS")));
}

constexpr ImVec2 kDeviceFrom{450, 94}, kDeviceTo{830, 126};

void DrawDevice(const Canvas& canvas, const State& s) {
    bool on = s.selected == kDeviceRow;
    ImU32 color = on ? kOrange : kWhite;
    canvas.Fill(kDeviceFrom, kDeviceTo, on ? IM_COL32(120, 120, 120, 110) : IM_COL32(0, 0, 0, 120), 3);
    canvas.Centered(Face::Menu, {640, 118}, 0.8f, color,
                    Translate(*s.device == Device::Controller ? "CONTROLLER" : "KEYBOARD AND MOUSE"));
    canvas.Arrow({kDeviceFrom.x + 12, 110}, -11, color);
    canvas.Arrow({kDeviceTo.x - 12, 110}, 11, color);
}

void DrawBox(const Canvas& canvas, const State& s, const Box& box, bool on) {
    ImVec2 to{box.at.x + box.width, box.at.y + kBoxHeight};
    canvas.Fill(box.at, to, on ? IM_COL32(70, 66, 58, 225) : IM_COL32(8, 8, 8, 215), 4);
    canvas.Frame(box.at, to, on ? kOrange : IM_COL32(170, 170, 166, 200), on ? 2.5f : 1.5f, 4);
    float x = box.at.x + 12;
    if (box.sign) {
        game_font::DrawCentered(canvas.List(), Face::Menu, canvas.At({box.at.x + 24, box.at.y + kBoxHeight / 2}),
                                0.8f * canvas.Scale(), IM_COL32_WHITE, box.sign);
        x = box.at.x + 46;
    }
    float room = to.x - x - 8;
    canvas.Text(Face::Menu, {x, box.at.y + 17}, 0.52f, kGray, Caption(s, box), room);
    std::u16string bound = IsStick(box) ? BoundToStick(*s.device, box) : Bound(*s.device, ControlsOf(box).front());
    canvas.Text(Face::Menu, {x, box.at.y + 38}, 0.74f, on ? kOrange : kWhite, bound, room);
}

constexpr float kPartsLeft = 390, kPartsRight = 890, kPartsTop = 262, kPartHeight = 42;

void DrawParts(const Canvas& canvas, const State& s) {
    const Box& box = Boxes()[size_t(s.selected)];
    std::vector<size_t> all = ControlsOf(box);
    float low = kPartsTop + kPartHeight * float(all.size());
    canvas.Fill({0, 86}, controls_layout::kCanvas, IM_COL32(0, 0, 0, 150));
    canvas.Fill({kPartsLeft - 10, kPartsTop - 56}, {kPartsRight + 10, low + 10}, IM_COL32(10, 10, 10, 250), 4);
    canvas.Frame({kPartsLeft - 10, kPartsTop - 56}, {kPartsRight + 10, low + 10}, IM_COL32(170, 170, 166, 255), 2, 4);
    canvas.Text(Face::Menu, {kPartsLeft + 12, kPartsTop - 20}, 0.95f, kGray, Translate(box.id));
    for (size_t i = 0; i < all.size(); i++) {
        bool on = int(i) == *s.part;
        float top = kPartsTop + kPartHeight * float(i);
        if (on) canvas.Fill({kPartsLeft, top}, {kPartsRight, top + kPartHeight}, IM_COL32(120, 120, 120, 110), 3);
        ImU32 color = on ? kOrange : kWhite;
        constexpr float kValue = 250;  // where the keys start
        const char* id = controls::kAll[all[i]].id;
        canvas.Text(Face::Menu, {kPartsLeft + 12, top + 29}, 0.78f, color, Translate(id), kValue - 22);
        canvas.Text(Face::Menu, {kPartsLeft + kValue, top + 29}, 0.78f, color, Bound(*s.device, all[i]),
                    kPartsRight - kPartsLeft - kValue - 8);
    }
}

struct Prompt {
    char16_t sign;
    const char* text;
    Command command;
};
std::vector<Prompt> Prompts() {
    return {{game_font::kButtonA, "SELECT", Command::Select},
            {game_font::kButtonB, "GO BACK", Command::Back},
            {game_font::kButtonX, "RESET", Command::Reset},
            {game_font::kButtonY, "PRESETS", Command::Presets}};
}
constexpr float kPromptsBase = 684, kPromptSize = 0.8f, kPromptStep = 262, kPromptsLeft = 150;

void DrawPrompts(const Canvas& canvas) {
    float x = kPromptsLeft;
    for (const Prompt& p : Prompts()) {
        canvas.Text(Face::Menu, {x, kPromptsBase}, kPromptSize, IM_COL32_WHITE, {&p.sign, 1});
        canvas.Text(Face::Menu, {x + 34, kPromptsBase}, kPromptSize, kWhite, Translate(p.text));
        x += kPromptStep;
    }
}

bool Inside(ImVec2 p, ImVec2 from, ImVec2 to) { return p.x >= from.x && p.x < to.x && p.y >= from.y && p.y < to.y; }

// the pointer picks what it moves over, a click acts on it
void Mouse(State& s, const Canvas& canvas) {
    const ImGuiIO& io = ImGui::GetIO();
    if (rebind::Active() || !ImGui::IsMousePosValid()) return;
    ImVec2 at = canvas.From(io.MousePos);
    bool moved = io.MouseDelta.x || io.MouseDelta.y, clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    if (!moved && !clicked) return;
    float x = kPromptsLeft;
    for (const Prompt& p : Prompts()) {
        if (clicked && Inside(at, {x, kPromptsBase - 30}, {x + kPromptStep - 20, kPromptsBase + 12}))
            return Do(s, p.command);
        x += kPromptStep;
    }
    if (s.part) {
        size_t rows = std::size(kStickParts) + 1;
        if (!Inside(at, {kPartsLeft, kPartsTop}, {kPartsRight, kPartsTop + kPartHeight * float(rows)})) return;
        s.part = int((at.y - kPartsTop) / kPartHeight);
        if (clicked) Do(s, Command::Select);
        return;
    }
    std::optional<int> over;
    if (Inside(at, kDeviceFrom, kDeviceTo)) over = kDeviceRow;
    for (size_t i = 0; i < Boxes().size(); i++) {
        const Box& box = Boxes()[i];
        if (Inside(at, box.at, {box.at.x + box.width, box.at.y + kBoxHeight})) over = int(i);
    }
    if (!over) return;
    s.selected = *over;
    if (clicked) Do(s, Command::Select);
}

}  // namespace

void Open(const Actions& actions, From from) {
    std::lock_guard lock(g_state.lock);
    State& s = g_state;
    s.open = true;
    s.from = from;
    s.actions = actions;
    s.opened = Clock::now();
    if (!s.device) s.device = input::AnyController() ? Device::Controller : Device::Keyboard;
    s.selected = kDeviceRow;
    s.held.set();  // what opened it is still held
}

bool IsOpen() {
    std::lock_guard lock(g_state.lock);
    return g_state.open;
}

bool PresetsAsked() {
    std::lock_guard lock(g_state.lock);
    return std::exchange(g_state.presets_asked, false);
}

void Pad(input::Pad& pad) {
    std::lock_guard lock(g_state.lock);
    State& s = g_state;
    if (!s.open && !s.drain) return;
    Held held = HeldOn(pad);
    pad = input::Pad{.connected = pad.connected};
    if (!s.open) {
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
    if (!s.open) return;
    ImGuiIO& io = ImGui::GetIO();
    if (!app::panel::IsOpen()) io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
    constexpr float kFadeSeconds = 0.15f;
    float alpha = std::min(1.0f, std::chrono::duration<float>(Clock::now() - s.opened).count() / kFadeSeconds);
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    Canvas canvas(list, io.DisplaySize, controls_layout::kCanvas, alpha);
    if (!app::panel::IsOpen()) Mouse(s, canvas);
    if (!s.open) return;

    list->AddRectFilled({0, 0}, io.DisplaySize, IM_COL32(6, 6, 8, int(236 * alpha)));
    DrawTitle(canvas);
    DrawDevice(canvas, s);
    gamepad_art::Draw(list, canvas.At(controls_layout::kArt), controls_layout::kArtScale * canvas.Scale(), alpha);
    // the selected line over the others
    for (bool on : {false, true})
        for (size_t i = 0; i < Boxes().size(); i++)
            if ((int(i) == s.selected) == on)
                canvas.Line(Boxes()[i].line, on ? kOrange : IM_COL32(150, 150, 146, 150), on ? 3.0f : 1.6f);
    for (size_t i = 0; i < Boxes().size(); i++) DrawBox(canvas, s, Boxes()[i], int(i) == s.selected);
    if (s.part) DrawParts(canvas, s);
    DrawPrompts(canvas);
}

}  // namespace controls_screen
