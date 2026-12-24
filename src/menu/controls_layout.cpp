#include "menu/controls_layout.h"

#include <array>
#include <cmath>

#include "menu/game_font.h"
#include "menu/gamepad_art.h"

namespace controls_layout {

namespace {

using namespace gamepad_art;
using namespace game_font;

// What differs between the two places. The turns are ordered so that no line crosses another
struct Plan {
    float left, right, side_width;               // the columns beside the controller
    std::array<float, 4> left_rows, left_turns;  // middles of the boxes, and where their lines turn
    std::array<float, 7> right_rows, right_turns;
    float bottom, bottom_width, bottom_step;
    float up_turn, side_turn, stick_turn;  // of the lines to the bottom row
};

std::vector<Box> Boxes(const Layout& layout, const Plan& plan) {
    const float scale = layout.art_scale;
    const float button = kButtonRadius * scale + 3, stick = (kStickRadius + 6) * scale, arm = kDpadArm * scale;
    auto on = [&](ImVec2 part, float dx = 0, float dy = 0) {
        return ImVec2(layout.art.x + part.x * scale + dx, layout.art.y + part.y * scale + dy);
    };
    // a line leaves its button straight, turns and ends at the box's middle
    auto side = [&](const char* id, char16_t sign, bool to_right, size_t row, std::vector<ImVec2> from) {
        float middle = (to_right ? plan.right_rows[row] : plan.left_rows[row]);
        float turn = (to_right ? plan.right_turns[row] : plan.left_turns[row]);
        from.push_back({turn, from.back().y});
        from.push_back({turn, middle});
        from.push_back({to_right ? plan.right : plan.left + plan.side_width, middle});
        return Box{id,
                   sign,
                   {to_right ? plan.right : plan.left, middle - layout.box_height / 2},
                   plan.side_width,
                   std::move(from)};
    };
    auto bottom = [&](const char* id, int place, std::vector<ImVec2> from, float turn) {
        float x = plan.left + float(place) * plan.bottom_step, middle = x + plan.bottom_width / 2;
        from.push_back({from.back().x, turn});
        from.push_back({middle, turn});
        from.push_back({middle, plan.bottom});
        return Box{id, 0, {x, plan.bottom}, plan.bottom_width, std::move(from)};
    };
    ImVec2 up = on(kDpad, 0, -arm), down = on(kDpad, 0, arm), left = on(kDpad, -arm), right = on(kDpad, arm);
    return {
        side("left_trigger", kTriggerLeft, false, 0, {on(kLeftTrigger, -31 * scale, 10)}),
        side("left_stick", 0, false, 1, {on(kLeftStick, -stick)}),
        side("back", 0, false, 2, {on(kBack, -13)}),
        side("start", 0, false, 3, {on(kStart, 0, 13), on(kStart, 0, 37)}),
        side("right_trigger", kTriggerRight, true, 0, {on(kRightTrigger, 31 * scale, 10)}),
        side("x", kButtonX, true, 1, {on(kX, 0, -button), on(kX, 0, -76)}),
        side("y", kButtonY, true, 2, {on(kY, button)}),
        side("b", kButtonB, true, 3, {on(kB, button)}),
        side("a", kButtonA, true, 4, {on(kA, button)}),
        side("black", kButtonBlack, true, 5, {on(kBlack, button)}),
        side("white", kButtonWhite, true, 6, {on(kWhite, button)}),
        bottom("dpad_up", 0, {up, {up.x, up.y - 24}, {up.x - 70, up.y - 24}}, plan.up_turn),
        bottom("dpad_left", 1, {left, {left.x - 14, left.y}}, plan.side_turn),
        bottom("dpad_down", 2, {down}, plan.side_turn),
        bottom("dpad_right", 3, {right, {right.x + 14, right.y}}, plan.up_turn),
        bottom("right_stick", 4, {on(kRightStick, 0, stick)}, plan.stick_turn),
    };
}

Layout MakeWindow() {
    Layout l{.canvas = {1280, 720},
             .text = 1,
             .caption = 0.54f,
             .title = {{34, 26}, {1246, 82}},
             .device = {{450, 94}, {830, 126}},
             .art = {640, 338},
             .art_scale = 1.6f,
             .box_height = 46,
             .boxes = {},
             .parts = {{390, 262}, {890, 472}},
             .prompts = {150, 684},
             .prompt_step = 262};
    l.boxes = Boxes(l, {.left = 34,
                        .right = 986,
                        .side_width = 260,
                        .left_rows = {164, 242, 326, 404},
                        .left_turns = {360, 344, 370, 380},
                        .right_rows = {164, 220, 276, 332, 388, 444, 500},
                        .right_turns = {920, 960, 946, 932, 918, 904, 886},
                        .bottom = 580,
                        .bottom_width = 232,
                        .bottom_step = 246,
                        .up_turn = 546,
                        .side_turn = 560,
                        .stick_turn = 532});
    return l;
}

Layout MakeWall() {
    Layout l{.canvas = {1084, 960},
             .text = 1.38f,
             .caption = 0.92f,
             .title = {{24, 30}, {1060, 100}},
             .device = {{312, 118}, {772, 160}},
             .art = {542, 430},
             .art_scale = 1.4f,
             .box_height = 67,
             .boxes = {},
             .parts = {{222, 330}, {862, 600}},
             .prompts = {50, 900},
             .prompt_step = 256};
    l.boxes = Boxes(l, {.left = 24,
                        .right = 800,
                        .side_width = 260,
                        .left_rows = {209, 315, 425, 535},
                        .left_turns = {308, 298, 313, 319},
                        .right_rows = {209, 281, 353, 425, 497, 569, 641},
                        .right_turns = {768, 788, 781, 774, 767, 760, 750},
                        .bottom = 752,
                        .bottom_width = 196,
                        .bottom_step = 210,
                        .up_turn = 716,
                        .side_turn = 732,
                        .stick_turn = 700});
    return l;
}

}  // namespace

const Layout& OnWindow() {
    static const Layout layout = MakeWindow();
    return layout;
}

const Layout& OnWall() {
    static const Layout layout = MakeWall();
    return layout;
}

int Next(const Layout& layout, int box, int dx, int dy) {
    const std::vector<Box>& boxes = layout.boxes;
    if (box < 0) return dy > 0 ? 0 : box;
    auto middle = [&](const Box& b) { return ImVec2(b.at.x + b.width / 2, b.at.y + layout.box_height / 2); };
    constexpr float kAside = 4;  // straight ahead counts for more than near
    ImVec2 from = middle(boxes[size_t(box)]);
    int best = dy < 0 ? -1 : box;
    float least = 1e9f;
    for (size_t i = 0; i < boxes.size(); i++) {
        ImVec2 to = middle(boxes[i]);
        float ahead = (to.x - from.x) * float(dx) + (to.y - from.y) * float(dy);
        float aside = std::abs(dx ? to.y - from.y : to.x - from.x);
        // up and down keep to their column, unless there is nothing but the row below
        if (ahead < 10 || (dy < 0 && aside > boxes.front().width)) continue;
        if (ahead + kAside * aside >= least) continue;
        least = ahead + kAside * aside;
        best = int(i);
    }
    return best;
}

}  // namespace controls_layout
