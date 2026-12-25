// The mouse on the city's map. The console's cursor goes from one mark to the next in the order they stand in; here the
// one under the pointer is chosen at once, and a click is A on it. The marks know where on the menu their label goes.
#include <cmath>
#include <optional>

#include "game/menu_mouse.h"
#include "game/menus.h"
#include "input/pointer.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

// The navigator, which has the map and the race's display
constexpr uint32_t kMarks = 0x1E0;    // of each city
constexpr uint32_t kMap = 0x1F0;      // the large map
constexpr uint32_t kLabels = 0x2B4;   // the movie with the labels
constexpr uint32_t kCity = 0x320;     // shown now
constexpr uint32_t kSound = 0x334;    // of a step to the next mark
constexpr uint32_t kShow = 0xB1B70;   // thiscall(), puts the label at the mark chosen
constexpr uint32_t kLocked = 0xA8;    // of the map's vtable: thiscall(), whether the city is closed yet
constexpr uint32_t kView = 0x70;      // of the movie
constexpr uint32_t kAsks = 0x74;      // of the movie: 1 while it asks whether to play a tutorial
constexpr uint32_t kButtons = 0x2DC;  // what reads the player's
constexpr uint32_t kPressed = 0x206880, kUp = 4, kDown = 5;  // thiscall(button) on it
constexpr uint32_t kCities = 4;
constexpr uint32_t kStop = 0x18, kPlay = 8;  // of a sound's vtable

constexpr float kWide = 720, kHeight = 480;  // the menus in 16:9

enum class View { Marks, Race, Tutorials };

// The marks of a city
constexpr uint32_t kCount = 0x10, kList = 0x18, kChosen = 0x1C;
constexpr uint32_t kX = 0x28, kY = 0x2C;  // of a mark, on what the menus are laid out on

std::optional<uint32_t> MarkAt(uint32_t marks, float x, float y) {
    constexpr float kReach = 14;
    std::optional<uint32_t> nearest;
    float least = kReach;
    for (uint32_t i = 0; i < R32(marks + kCount); i++) {
        uint32_t mark = R32(R32(marks + kList) + i * 4);
        float away = std::hypot(G<float>(mark + kX) - x, G<float>(mark + kY) - y);
        // of two in one place, the one already chosen
        if (away < least || (away == least && i == R32(marks + kChosen))) nearest = i, least = away;
    }
    return nearest;
}

void Choose(X86Context& ctx, uint32_t navigator, uint32_t marks, uint32_t mark) {
    if (mark == R32(marks + kChosen)) return;
    W32(marks + kChosen, mark);
    menus::ThisCall(ctx, kShow, navigator, {});
    if (uint32_t sound = R32(navigator + kSound)) {
        menus::ThisCall(ctx, R32(R32(sound) + kStop), sound, {});
        menus::ThisCall(ctx, R32(R32(sound) + kPlay), sound, {});
    }
}

// The questions, whether to go to a mark and whether to play a tutorial, are part of the movie, not a list: only up and
// down reach them, each of which goes to the other answer. They open at No, and the presses since tell where they are.
struct Question {
    bool open = false, yes = false;
    std::optional<bool> goal;  // the answer pointed at, not there yet
    bool pick = false;
};
Question g_question;

std::optional<bool> AnswerAt(float y) {
    if (y >= 356 && y < 382) return true;
    if (y >= 382 && y < 408) return false;
    return std::nullopt;
}

void Answer(X86Context& ctx, uint32_t buttons, const menu_mouse::Pointer& mouse) {
    Question& q = g_question;
    if (!q.open) q = {.open = true};
    auto pressed = [&](uint32_t button) { return uint8_t(menus::ThisCall(ctx, kPressed, buttons, {button})) != 0; };
    if (pressed(kUp) || pressed(kDown)) q.yes = !q.yes;
    std::optional<bool> answer = AnswerAt(mouse.y * kHeight);
    if (answer && (mouse.moved || mouse.clicked)) q.goal = answer, q.pick = mouse.clicked;
    if (!q.goal || menu_mouse::Pressing()) return;
    if (*q.goal != q.yes) return menu_mouse::Press("dpad_up");
    q.goal.reset();
    if (q.pick) menu_mouse::Press("a");
}

// The button whose words or picture are clicked. They stay in place in every language, only their length changes.
const char* ButtonAt(View view, float x, float y) {
    if (y >= 415 && y < 445) return x < 330 && view != View::Race ? "x" : x < 400 ? nullptr : x < 565 ? "b" : "a";
    if (view == View::Marks && y >= 108 && y < 136 && x >= 55 && x < 260)
        return x < 88 ? "left_trigger" : "right_trigger";
    if (view == View::Tutorials && y >= 210 && y < 265 && x >= 205) {
        if (x < 260) return "dpad_left";
        if (x >= 620) return "dpad_right";
    }
    return nullptr;
}

void Point(X86Context& ctx, uint32_t navigator) {
    if (!pointer::g_in_menus || menus::InFront() != menus::kCityMap) return;
    uint32_t labels = R32(navigator + kLabels);
    View view = View(R32(labels + kView));
    bool asks = view == View::Race || (view == View::Tutorials && R32(labels + kAsks) == 1);
    if (!asks) g_question.open = false;
    menu_mouse::Pointer mouse = menu_mouse::Take();
    if (const char* button = mouse.clicked ? ButtonAt(view, mouse.x * kWide, mouse.y * kHeight) : nullptr) {
        menu_mouse::Press(button);
    } else if (asks) {
        Answer(ctx, R32(navigator + kButtons), mouse);
    } else if (mouse.wheel) {
        bool back = mouse.wheel > 0;
        if (view == View::Marks)
            menu_mouse::Press(back ? "left_trigger" : "right_trigger");  // the city
        else
            menu_mouse::Press(back ? "dpad_left" : "dpad_right");
    } else if (view == View::Tutorials) {
        if (mouse.clicked) menu_mouse::Press("a");
    } else if (mouse.moved || mouse.clicked) {
        uint32_t city = R32(navigator + kCity), map = R32(navigator + kMap);
        if (city >= kCities || uint8_t(menus::ThisCall(ctx, R32(R32(map) + kLocked), map, {}))) return;
        uint32_t marks = R32(navigator + kMarks + city * 4);
        std::optional<uint32_t> mark = MarkAt(marks, mouse.x * menu_mouse::Width(), mouse.y * kHeight);
        if (!mark) return;
        Choose(ctx, navigator, marks, *mark);
        if (mouse.clicked) menu_mouse::Press("a");
    }
}

}  // namespace

// The map's own look at the controller, once a frame while it is open: thiscall()
X86_EXTERN_FUNC(__imp__sub_000B2520);
X86_FUNC(sub_000B2520) {
    Point(ctx, ctx.ecx);
    __imp__sub_000B2520(ctx, base);
}
