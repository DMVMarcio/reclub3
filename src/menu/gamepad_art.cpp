#include "menu/gamepad_art.h"

#include <iterator>
#include <utility>

#include "menu/game_font.h"

namespace gamepad_art {

namespace {

// the right half of the body, from the middle of its top edge to the middle of its bottom one: Bezier curves, each
// going on from the last point
struct Curve {
    ImVec2 a, b, to;
};
constexpr ImVec2 kTop{0, -104};
constexpr Curve kHalf[] = {
    {{22, -104}, {40, -110}, {62, -117}},  // the cable's recess up to the shoulder
    {{84, -124}, {112, -122}, {128, -98}}, {{146, -70}, {156, -30}, {157, 12}},  // the side
    {{159, 52}, {156, 92}, {146, 112}},                                          // the grip
    {{137, 130}, {116, 128}, {105, 108}},  {{94, 88}, {82, 66}, {58, 62}},       // the hollow between the grips
    {{38, 59}, {18, 59}, {0, 59}},
};

class Pen {
public:
    Pen(ImDrawList* list, ImVec2 center, float scale, float alpha)
        : list_(list), center_(center), scale_(scale), alpha_(alpha) {}

    ImVec2 At(ImVec2 p) const { return {center_.x + p.x * scale_, center_.y + p.y * scale_}; }
    float Size(float length) const { return length * scale_; }
    ImU32 Gray(int level, float alpha = 1.0f) const { return Color(level, level, level, alpha); }
    ImU32 Color(int r, int g, int b, float alpha = 1.0f) const {
        return IM_COL32(r, g, b, int(255.0f * alpha * alpha_));
    }

    // the body around its own middle, larger or smaller
    void Body(float grow, ImVec2 shift, ImU32 color, float line = 0) const {
        constexpr int kPieces = 10;
        ImVec2 from = kTop;
        list_->PathClear();
        auto place = [&](ImVec2 p) { return At({p.x * grow + shift.x, p.y * grow + shift.y}); };
        list_->PathLineTo(place(from));
        for (const Curve& c : kHalf) list_->PathBezierCubicCurveTo(place(c.a), place(c.b), place(c.to), kPieces);
        auto mirror = [&](ImVec2 p) { return place({-p.x, p.y}); };
        for (size_t i = std::size(kHalf); i-- > 0;) {
            ImVec2 to = i ? kHalf[i - 1].to : kTop;
            list_->PathBezierCubicCurveTo(mirror(kHalf[i].b), mirror(kHalf[i].a), mirror(to), kPieces);
        }
        list_->_Path.pop_back();  // the first point again
        if (line > 0)
            list_->PathStroke(color, ImDrawFlags_Closed, Size(line));
        else
            list_->PathFillConcave(color);
    }

    void Disc(ImVec2 at, float radius, ImU32 color) const { list_->AddCircleFilled(At(at), Size(radius), color, 48); }
    void Ring(ImVec2 at, float radius, ImU32 color, float line) const {
        list_->AddCircle(At(at), Size(radius), color, 48, Size(line));
    }
    void Box(ImVec2 from, ImVec2 to, ImU32 color, float round) const {
        list_->AddRectFilled(At(from), At(to), color, Size(round));
    }

private:
    ImDrawList* list_;
    ImVec2 center_;
    float scale_, alpha_;
};

void Trigger(const Pen& pen, ImVec2 at) {
    pen.Box({at.x - 31, at.y - 9}, {at.x + 31, at.y + 34}, pen.Gray(74), 11);
    pen.Box({at.x - 28, at.y - 6}, {at.x + 28, at.y + 34}, pen.Gray(38), 9);
}

void Stick(const Pen& pen, ImVec2 at) {
    pen.Disc(at, kStickRadius + 6, pen.Gray(14));
    pen.Ring(at, kStickRadius + 6, pen.Gray(78), 1);
    for (int i = 0; i < 6; i++) pen.Disc({at.x, at.y - i * 0.5f}, kStickRadius - i * 2.2f, pen.Gray(30 + i * 5));
    pen.Ring({at.x, at.y - 2.5f}, kStickRadius - 12, pen.Gray(30), 1.5f);
}

void Dpad(const Pen& pen) {
    constexpr float kHalfWidth = 9;
    pen.Disc(kDpad, kDpadRadius, pen.Gray(14));
    pen.Ring(kDpad, kDpadRadius, pen.Gray(78), 1);
    for (auto [grow, level] : {std::pair{0.0f, 92}, std::pair{1.5f, 48}}) {
        float arm = kDpadArm - grow, half = kHalfWidth - grow;
        pen.Box({kDpad.x - half, kDpad.y - arm}, {kDpad.x + half, kDpad.y + arm}, pen.Gray(level), 3);
        pen.Box({kDpad.x - arm, kDpad.y - half}, {kDpad.x + arm, kDpad.y + half}, pen.Gray(level), 3);
    }
}

}  // namespace

void Draw(ImDrawList* list, ImVec2 center, float scale, float alpha) {
    Pen pen(list, center, scale, alpha);
    pen.Box({-4, -130}, {4, -100}, pen.Gray(40), 0);  // the cable
    Trigger(pen, kLeftTrigger);
    Trigger(pen, kRightTrigger);

    constexpr int kLayers = 9;  // lighter towards the middle and up, as if lit from above
    pen.Body(1.0f, {0, 0}, pen.Gray(26));
    for (int i = 1; i < kLayers; i++) pen.Body(1.0f - i * 0.018f, {0, -i * 0.7f}, pen.Gray(26 + i * 2, 0.6f));
    pen.Body(1.0f, {0, 0}, pen.Gray(128), 1.6f);

    pen.Disc({0, -48}, 35, pen.Gray(16));
    pen.Ring({0, -48}, 35, pen.Gray(84), 1.2f);
    pen.Disc({0, -48}, 26, pen.Color(120, 14, 14));  // the menus' red
    pen.Ring({0, -48}, 26, pen.Color(200, 40, 40), 1.2f);

    Stick(pen, kLeftStick);
    Stick(pen, kRightStick);
    Dpad(pen);
    for (ImVec2 at : {kBack, kStart}) {
        pen.Disc(at, 8, pen.Gray(12));
        pen.Disc(at, 6, pen.Gray(88));
    }

    // the game's own buttons, set on their middle
    using namespace game_font;
    struct Button {
        ImVec2 at;
        char16_t sign;
        float size;
    };
    constexpr float kSign = 0.95f;
    for (const Button& b : {Button{kA, kButtonA, kSign}, Button{kB, kButtonB, kSign}, Button{kX, kButtonX, kSign},
                            Button{kY, kButtonY, kSign}, Button{kBlack, kButtonBlack, kSign * 0.85f},
                            Button{kWhite, kButtonWhite, kSign * 0.85f}}) {
        pen.Disc(b.at, kButtonRadius * b.size / kSign + 2, pen.Gray(12));
        game_font::DrawCentered(list, Face::Menu, pen.At(b.at), b.size * scale, pen.Gray(255), b.sign);
    }
}

}  // namespace gamepad_art
