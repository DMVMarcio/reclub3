// The game's lists still have the mouse of some other version: with a pointer object, each asks 0x34A4A0 where to move
// to, but nothing on the console makes one. Here there is an object ([0x568294]), and the answer is ours, as the game's own knows
// nothing of a list written on a building. It is asked only by the list that takes the player's buttons, so a question
// over a menu, or one on its way out, needs nothing here.
#include "game/menu_mouse.h"

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <mutex>
#include <optional>
#include <utility>

#include "app/app.h"
#include "common/picture_shape.h"
#include "common/quick_menus.h"
#include "core/input.h"
#include "game/menu_list.h"
#include "game/menu_wall.h"
#include "game/menus.h"
#include "input/controls.h"
#include "input/pointer.h"
#include "input/rebind.h"
#include "input/typing.h"
#include "menu/controls_screen.h"

using namespace kernel;
using namespace menu_list;

namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr uint32_t kShownRows = 0x349150;  // thiscall(page, selected, top, &first row's y, &first, &last)

// What the lists are laid out on: 720 wide in 16:9 and in the middle of anything wider, 640 in 4:3
constexpr float kWallSize = 512, kScreenHeight = 480;
constexpr uint32_t kPictureWidth = 0x4B4D60;
float ScreenWidth() { return picture_shape::Wider() ? 720.0f : float(R32(kPictureWidth)); }

// a button is held as briefly as a thumb does, and for as many frames as the game needs, also where one takes long
constexpr auto kHeld = 100ms, kLetGo = 60ms;
constexpr int kPolls = 4;

struct State {
    std::mutex lock;
    pointer::News news;                // clicks and notches not acted on yet
    Clock::time_point asked;           // the last time a list asked
    std::optional<uint32_t> goal;      // the row the selection is on its way to
    bool pick = false;                 // and pick it there
    size_t button = controls::kCount;  // pressed for the player
    Clock::time_point pressed;
    int polls = 0;  // since
} g_state;

void Read(State& s) {
    pointer::News n = pointer::Take();
    s.news.x = n.x;
    s.news.y = n.y;
    s.news.moved |= n.moved;
    s.news.wheel += n.wheel;
    for (int b = 0; b < pointer::kButtons; b++) s.news.clicks[b] = std::min(s.news.clicks[b] + n.clicks[b], 1);
}

void Press(State& s, const char* control) {
    s.button = controls::Index(control);
    s.pressed = Clock::now();
    s.polls = 0;
}

// the pointer on what the menus are laid out on
ImVec2 OnMenu(const pointer::News& news) {
    ImVec2 window = ImGui::GetIO().DisplaySize, at(news.x * window.x, news.y * window.y);
    if (menus::InFrontEnd()) {
        ImVec2 part = menu_wall::OnWall(at);
        return {part.x * kWallSize, part.y * kWallSize};
    }
    float shape = app::FrameAspect(), height = std::min(window.y, window.x / shape);
    // the menus keep the middle of a picture wider than the console's
    float width = height * (picture_shape::Wider() ? 16.0f / 9.0f : shape);
    return {((at.x - window.x / 2) / width + 0.5f) * ScreenWidth(),
            ((at.y - window.y / 2) / height + 0.5f) * kScreenHeight};
}

uint32_t Width(uint32_t list) {
    uint32_t width = 0;
    for (uint32_t c = 0; c < R32(list + kColumnCount); c++)
        width += R32(R32(list + kColumns) + c * kColumnSize + kColumnWidth);
    return width;
}

// How far below its row a list shows it. Each screen's layout places the texts within the rows: most are centred there,
// but those of the saved profiles are more than a row lower, and the bar behind the selected one follows them.
float Below(uint32_t list) {
    constexpr float kLineHeight = 44;  // of the lists' font, at a zoom of 1
    for (uint32_t c = 0; c < R32(list + kColumnCount); c++) {
        uint32_t column = R32(list + kColumns) + c * kColumnSize;
        if (!R16(R32(list + kColumnNames) + c * kNameSize) || !R32(column + kColumnWidth)) continue;
        float middle = float(int32_t(R32(column + kColumnTextOffset))) + kLineHeight * G<float>(list + kTextZoom) / 2;
        return middle - float(R32(list + kRowHeight)) / 2;
    }
    return 0;
}

struct Shown {
    int32_t top, first, last;  // where the first row is drawn, and which rows are
};

Shown ShownWith(X86Context& ctx, uint32_t list, uint32_t selected) {
    ctx.esp -= 12;
    uint32_t out = ctx.esp;
    menus::ThisCall(ctx, kShownRows, list, {R32(list + kPage), selected, R32(list + kTop), out, out + 4, out + 8});
    Shown shown{int32_t(R32(out)), int32_t(R32(out + 4)), int32_t(R32(out + 8))};
    ctx.esp += 12;
    return shown;
}

// the row at a place, if it can be selected
std::optional<uint32_t> RowAt(X86Context& ctx, uint32_t list, ImVec2 at) {
    at.y -= Below(list);
    float left = float(int32_t(R32(list + kLeft))), top = float(int32_t(R32(list + kTop)));
    if (at.x < left || at.x >= left + float(Width(list))) return std::nullopt;
    if (at.y < top || at.y >= top + float(int32_t(R32(list + kHeight)))) return std::nullopt;
    Shown shown = ShownWith(ctx, list, Selected(list));
    int32_t row = shown.first + int32_t(std::floor((at.y - float(shown.top)) / float(R32(list + kRowHeight))));
    if (row < shown.first || row > shown.last || RowFlags(list, uint32_t(row)) & kNotSelectable) return std::nullopt;
    return uint32_t(row);
}

// the row so many rows on that can be selected, or the last one before the end
uint32_t RowAfter(uint32_t list, uint32_t row, int32_t steps) {
    int32_t way = steps < 0 ? -1 : 1, count = int32_t(R32(list + kRowCount + R32(list + kPage) * 4));
    for (int32_t at = int32_t(row) + way; steps && at >= 0 && at < count; at += way) {
        if (RowFlags(list, uint32_t(at)) & kNotSelectable) continue;
        row = uint32_t(at);
        steps -= way;
    }
    return row;
}

// how far to move the selection
int32_t Steps(X86Context& ctx, uint32_t list) {
    State& s = g_state;
    std::lock_guard lock(s.lock);
    Read(s);
    pointer::News news = s.news;
    s.news.moved = false;
    s.news.wheel = s.news.clicks[pointer::kLeft] = 0;
    uint32_t selected = Selected(list);
    if (controls_screen::Covers() || !R32(list + kRowCount + R32(list + kPage) * 4)) {
        s.goal.reset();
        return 0;
    }
    s.asked = Clock::now();
    bool clicked = news.clicks[pointer::kLeft];
    if (news.moved || clicked) {
        std::optional<uint32_t> row = RowAt(ctx, list, OnMenu(news));
        // a long list keeps the selection in its middle: following the pointer, it would run away under it
        if (row && !clicked && ShownWith(ctx, list, *row).first != ShownWith(ctx, list, selected).first) return 0;
        if (row || clicked) s.goal = row;
        s.pick = clicked && row;
    }
    if (news.wheel) {
        s.goal.reset();
        s.pick = false;
        if (!quick_menus::g_enabled || !Settled(list)) return -news.wheel;
        s.goal = RowAfter(list, selected, -news.wheel);
    }
    if (!s.goal) return 0;
    if (quick_menus::g_enabled && Settled(list) && *s.goal != selected) {
        Select(ctx, list, *s.goal);
        selected = Selected(list);
        if (*s.goal != selected) s.goal.reset();
        if (!s.pick) return 0;
    } else if (R32(list + kMoving) || R32(list + kStepsLeft)) {
        return 0;
    }
    if (!s.goal) return 0;
    if (*s.goal == selected) {
        s.goal.reset();
        if (!s.pick) return 0;
        // on what is changed by left and right, the half that is clicked says which
        float middle = float(int32_t(R32(list + kLeft))) + float(Width(list)) / 2;
        Press(s, !(RowFlags(list, selected) & kSteps) ? "a" : OnMenu(news).x < middle ? "dpad_left" : "dpad_right");
        return 0;
    }
    // the game counts the rows it stops at only
    int32_t way = *s.goal > selected ? 1 : -1, steps = 0;
    for (uint32_t row = selected; row != *s.goal;) {
        row += uint32_t(way);
        if (!(RowFlags(list, row) & kNotSelectable)) steps += way;
    }
    return steps;
}

// What a click does on a screen that has nothing to point at
void WithoutList(State& s) {
    bool clicked = std::exchange(s.news.clicks[pointer::kLeft], 0);
    int wheel = std::exchange(s.news.wheel, 0);
    uint32_t screen = menus::InFront();
    if (menus::InGarage()) {
        // the garage's pictures go around at the top: the one in the middle is picked, those beside it come to it
        constexpr float kPictures = 0.3f, kMiddle = 0.16f;
        float beside = s.news.y < kPictures ? s.news.x - 0.5f : 0;
        if (wheel) return Press(s, wheel > 0 ? "dpad_left" : "dpad_right");
        if (clicked && std::abs(beside) > kMiddle) return Press(s, beside < 0 ? "dpad_left" : "dpad_right");
    }
    // the others wait for one button, which any place is good for; the city's map only does not ask while it opens
    if (clicked && screen != menus::kCityMap) Press(s, screen == menus::kTitleScreen ? "start" : "a");
}

}  // namespace

namespace menu_mouse {

void Pad(input::Pad& pad) {
    const bool open = menus::Open();
    pointer::SetDriving(!open && menus::InRace());
    State& s = g_state;
    std::lock_guard lock(s.lock);
    Read(s);
    if (!pointer::g_in_menus || !open || rebind::Active()) {
        s.news = {.x = s.news.x, .y = s.news.y};
        s.button = controls::kCount;
        return;
    }
    pointer::Claim();
    if (std::exchange(s.news.clicks[pointer::kRight], 0)) Press(s, "b");
    if (Clock::now() - s.asked > 700ms && !controls_screen::Covers() && !typing::Active()) WithoutList(s);
    if (s.button < controls::kCount && (Clock::now() - s.pressed < kHeld || s.polls < kPolls)) {
        controls::Press(pad, s.button);
        s.polls++;
    }
}

Pointer Take() {
    State& s = g_state;
    std::lock_guard lock(s.lock);
    Read(s);
    s.asked = Clock::now();
    ImVec2 at = OnMenu(s.news);
    return {at.x / ScreenWidth(), at.y / kScreenHeight, std::exchange(s.news.moved, false),
            std::exchange(s.news.clicks[pointer::kLeft], 0) != 0, std::exchange(s.news.wheel, 0)};
}

void Press(const char* control) {
    std::lock_guard lock(g_state.lock);
    ::Press(g_state, control);
}

bool Pressing() {
    std::lock_guard lock(g_state.lock);
    return Clock::now() - g_state.pressed < kHeld + kLetGo;
}

float Width() { return ScreenWidth(); }

}  // namespace menu_mouse

// How many rows a list moves for the mouse: thiscall(&whether it says)
X86_FUNC(sub_0034A4A0) {
    int32_t steps = Steps(ctx, ctx.ecx);
    G<uint8_t>(R32(ctx.esp + 4)) = steps != 0;
    Return(ctx, uint32_t(steps), 1);
}
