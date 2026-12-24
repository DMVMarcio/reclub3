#include "menu/controls_layout.h"

#include <cmath>

#include "menu/game_font.h"
#include "menu/gamepad_art.h"

namespace controls_layout {

namespace {

using namespace gamepad_art;

constexpr float kLeft = 34, kRight = 986, kSideWidth = 260;
constexpr float kBottom = 580, kBottomWidth = 232, kBottomStep = 246;

constexpr ImVec2 On(ImVec2 part, float dx = 0, float dy = 0) {
    return {kArt.x + part.x * kArtScale + dx, kArt.y + part.y * kArtScale + dy};
}

// A line leaves its button straight, turns at x and ends at the box's middle
Box Side(const char* id, char16_t sign, bool right, float middle, std::vector<ImVec2> from, float turn) {
    float edge = right ? kRight : kLeft + kSideWidth;
    from.push_back({turn, from.back().y});
    from.push_back({turn, middle});
    from.push_back({edge, middle});
    return {id, sign, {right ? kRight : kLeft, middle - kBoxHeight / 2}, kSideWidth, std::move(from)};
}

Box Bottom(const char* id, int place, std::vector<ImVec2> from, float turn) {
    float x = kLeft + float(place) * kBottomStep, middle = x + kBottomWidth / 2;
    from.push_back({from.back().x, turn});
    from.push_back({middle, turn});
    from.push_back({middle, kBottom});
    return {id, 0, {x, kBottom}, kBottomWidth, std::move(from)};
}

std::vector<Box> Make() {
    using namespace game_font;
    constexpr float kButton = kButtonRadius * kArtScale + 3, kStick = (kStickRadius + 6) * kArtScale;
    constexpr float kArm = kDpadArm * kArtScale;
    ImVec2 up = On(kDpad, 0, -kArm), down = On(kDpad, 0, kArm), left = On(kDpad, -kArm), right = On(kDpad, kArm);
    // the turns are ordered so that no line crosses another
    return {
        Side("left_trigger", kTriggerLeft, false, 164, {On(kLeftTrigger, -50, 10)}, 360),
        Side("left_stick", 0, false, 242, {On(kLeftStick, -kStick)}, 344),
        Side("back", 0, false, 326, {On(kBack, -13)}, 370),
        Side("start", 0, false, 404, {On(kStart, 0, 13), On(kStart, 0, 37)}, 380),
        Side("right_trigger", kTriggerRight, true, 164, {On(kRightTrigger, 50, 10)}, 920),
        Side("x", kButtonX, true, 220, {On(kX, 0, -kButton), On(kX, 0, -76)}, 960),
        Side("y", kButtonY, true, 276, {On(kY, kButton)}, 946),
        Side("b", kButtonB, true, 332, {On(kB, kButton)}, 932),
        Side("a", kButtonA, true, 388, {On(kA, kButton)}, 918),
        Side("black", kButtonBlack, true, 444, {On(kBlack, kButton)}, 904),
        Side("white", kButtonWhite, true, 500, {On(kWhite, kButton)}, 886),
        Bottom("dpad_up", 0, {up, {up.x, up.y - 24}, {up.x - 70, up.y - 24}}, 546),
        Bottom("dpad_left", 1, {left, {left.x - 14, left.y}}, 560),
        Bottom("dpad_down", 2, {down}, 560),
        Bottom("dpad_right", 3, {right, {right.x + 14, right.y}}, 546),
        Bottom("right_stick", 4, {On(kRightStick, 0, kStick)}, 532),
    };
}

}  // namespace

const std::vector<Box>& Boxes() {
    static const std::vector<Box> boxes = Make();
    return boxes;
}

int Next(int box, int dx, int dy) {
    const std::vector<Box>& boxes = Boxes();
    if (box < 0) return dy > 0 ? 0 : box;
    auto middle = [](const Box& b) { return ImVec2(b.at.x + b.width / 2, b.at.y + kBoxHeight / 2); };
    constexpr float kAside = 4;  // straight ahead counts for more than near
    ImVec2 from = middle(boxes[size_t(box)]);
    int best = dy < 0 ? -1 : box;
    float least = 1e9f;
    for (size_t i = 0; i < boxes.size(); i++) {
        ImVec2 to = middle(boxes[i]);
        float ahead = (to.x - from.x) * float(dx) + (to.y - from.y) * float(dy);
        float aside = std::abs(dx ? to.y - from.y : to.x - from.x);
        // up and down keep to their column, unless there is nothing but the row below
        if (ahead < 10 || (dy < 0 && aside > kSideWidth)) continue;
        if (ahead + kAside * aside >= least) continue;
        least = ahead + kAside * aside;
        best = int(i);
    }
    return best;
}

}  // namespace controls_layout
