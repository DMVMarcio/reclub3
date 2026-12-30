#include "menu/controls_layout.h"

#include <array>
#include <cmath>

#include "menu/gamepad_art.h"

namespace controls_layout {

namespace {

using namespace gamepad_art;

// What differs between the two places. The turns are ordered so that no line crosses another
struct Plan {
    float left, right, side_width;               // the columns beside the controller
    std::array<float, 5> left_rows, left_turns;  // middles of the boxes, and where their lines turn
    std::array<float, 7> right_rows, right_turns;
    float bottom, bottom_width, bottom_step;
    float up_turn, side_turn, stick_turn;  // of the lines to the bottom row
};

std::vector<Box> Boxes(const Layout& layout, const Plan& plan) {
    const float scale = layout.art_scale;
    const float button = kButtonRadius * scale + 3, stick = (kStickRing + 1) * scale;
    auto on = [&](ImVec2 part, float dx = 0, float dy = 0) {
        return ImVec2(layout.art.x + part.x * scale + dx, layout.art.y + part.y * scale + dy);
    };
    // a line leaves its button straight, turns and ends at the box's middle
    auto side = [&](const char* id, bool to_right, size_t row, std::vector<ImVec2> from) {
        float middle = (to_right ? plan.right_rows[row] : plan.left_rows[row]);
        float turn = (to_right ? plan.right_turns[row] : plan.left_turns[row]);
        from.push_back({turn, from.back().y});
        from.push_back({turn, middle});
        from.push_back({to_right ? plan.right : plan.left + plan.side_width, middle});
        return Box{
            id, {to_right ? plan.right : plan.left, middle - layout.box_height / 2}, plan.side_width, std::move(from)};
    };
    auto bottom = [&](const char* id, int place, std::vector<ImVec2> from, float turn) {
        float x = plan.left + float(place) * plan.bottom_step, middle = x + plan.bottom_width / 2;
        from.push_back({from.back().x, turn});
        from.push_back({middle, turn});
        from.push_back({middle, plan.bottom});
        return Box{id, {x, plan.bottom}, plan.bottom_width, std::move(from)};
    };
    // what is in the middle goes out over the others, in the order the boxes have
    constexpr float kOverX = -83, kOverMenu = -89, kOverView = -78;
    ImVec2 left = on({kDpad.x - kDpadArm, kDpad.y}), right = on({kDpad.x + kDpadArm, kDpad.y});
    return {
        side("left_trigger", false, 0, {on({kLeftTrigger.x - 15, kLeftTrigger.y})}),
        side("white", false, 1, {on({kLeftBumper.x - 24, kLeftBumper.y})}),
        side("back", false, 2, {on({kView.x, kView.y - 9}), on({kView.x, kOverView})}),
        side("left_stick", false, 3, {on(kLeftStick, -stick)}),
        side("left_thumb", false, 4, {on(kLeftStick, -stick * 0.7f, stick * 0.7f)}),
        side("right_trigger", true, 0, {on({kRightTrigger.x + 15, kRightTrigger.y})}),
        side("black", true, 1, {on({kRightBumper.x + 24, kRightBumper.y})}),
        side("start", true, 2, {on({kMenu.x, kMenu.y - 9}), on({kMenu.x, kOverMenu})}),
        side("x", true, 3, {on(kX, 0, -button), on({kX.x, kOverX})}),
        side("y", true, 4, {on(kY, button)}),
        side("b", true, 5, {on(kB, button)}),
        side("a", true, 6, {on(kA, button)}),
        bottom("dpad_up", 0, {on({kDpad.x - 8, kDpad.y - 17}), on({kDpad.x - 50, kDpad.y - 17})}, plan.up_turn),
        bottom("dpad_left", 1, {left, {left.x - 14, left.y}}, plan.side_turn),
        bottom("dpad_down", 2, {on({kDpad.x, kDpad.y + kDpadArm})}, plan.side_turn),
        bottom("dpad_right", 3, {right, {right.x + 14, right.y}}, plan.up_turn),
        bottom("right_stick", 4, {on(kRightStick, 0, stick)}, plan.stick_turn),
    };
}

Layout MakeWindow() {
    Layout l{.canvas = {1280, 720},
             .text = 1,
             .caption = 0.70f,
             .title = {{34, 26}, {1246, 82}},
             .device = {{450, 94}, {830, 126}},
             .art = {640, 344},
             .art_scale = 1.6f,
             .box_height = 50,
             .boxes = {},
             .parts = {{390, 262}, {890, 472}},
             .prompts = {150, 684},
             .prompt_step = 262};
    l.boxes = Boxes(l, {.left = 34,
                        .right = 986,
                        .side_width = 260,
                        .left_rows = {160, 228, 296, 364, 432},
                        .left_turns = {312, 326, 340, 354, 368},
                        .right_rows = {160, 217, 274, 331, 388, 445, 502},
                        .right_turns = {974, 965, 956, 946, 936, 926, 914},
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
             .caption = 1.02f,
             .title = {{24, 30}, {1060, 100}},
             .device = {{312, 118}, {772, 160}},
             .art = {542, 430},
             .art_scale = 1.35f,
             .box_height = 67,
             .boxes = {},
             .parts = {{222, 330}, {862, 600}},
             .prompts = {50, 900},
             .prompt_step = 256};
    l.boxes = Boxes(l, {.left = 24,
                        .right = 800,
                        .side_width = 260,
                        .left_rows = {209, 297, 385, 473, 561},
                        .left_turns = {290, 293, 299, 306, 313},
                        .right_rows = {209, 281, 353, 425, 497, 569, 641},
                        .right_turns = {792, 795, 790, 785, 780, 775, 770},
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
