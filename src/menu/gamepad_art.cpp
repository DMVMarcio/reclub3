#include "menu/gamepad_art.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>
#include <vector>

#include "input/pad_signs.h"
#include "menu/pad_symbols.h"
#include "menu/stroke_letters.h"

namespace gamepad_art {

namespace {

// the right half of the body, from the middle of its top edge to the middle of its bottom one: Bezier curves, each
// going on from the last point
struct Curve {
    ImVec2 a, b, to;
};
constexpr ImVec2 kTop{0, -92};
constexpr Curve kHalf[] = {
    {{18, -92}, {30, -90}, {44, -88}},                                        // under the bumpers
    {{76, -84}, {108, -86}, {128, -66}}, {{146, -44}, {156, -6}, {163, 44}},  // the shoulder and the side
    {{169, 88}, {166, 122}, {143, 125}},                                      // the grip
    {{120, 127}, {108, 98}, {92, 76}},   {{82, 62}, {70, 57}, {52, 57}},      // the hollow between the grips
    {{34, 57}, {18, 57}, {0, 57}},
};

ImU32 Color(int r, int g, int b, float alpha = 1) { return IM_COL32(r, g, b, int(255.0f * alpha)); }
ImU32 Gray(int level, float alpha = 1) { return Color(level, level, level, alpha); }

class Pen {
public:
    Pen(ImDrawList* list, ImVec2 center, float scale) : list_(list), center_(center), scale_(scale) {}

    ImDrawList* List() const { return list_; }
    ImVec2 At(ImVec2 p) const { return {center_.x + p.x * scale_, center_.y + p.y * scale_}; }
    float Size(float length) const { return length * scale_; }

    // the body around its own middle, larger or smaller
    void Body(float grow, ImVec2 shift, ImU32 color, float line = 0) const {
        constexpr int kPieces = 12;
        list_->PathClear();
        auto place = [&](ImVec2 p) { return At({p.x * grow + shift.x, p.y * grow + shift.y}); };
        list_->PathLineTo(place(kTop));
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
    void Box(ImVec2 from, ImVec2 to, ImU32 color, float round, ImDrawFlags corners = 0) const {
        list_->AddRectFilled(At(from), At(to), color, Size(round), corners);
    }
    // the smooth shape inside these corners, on the right or mirrored to the left
    void Shape(std::vector<ImVec2> points, bool left, ImU32 color, float line = 0) const {
        for (int times = 0; times < 4; times++) {  // each cuts the corners at a quarter of the sides
            std::vector<ImVec2> cut;
            for (size_t i = 0; i < points.size(); i++) {
                ImVec2 a = points[i], b = points[(i + 1) % points.size()];
                cut.push_back({a.x * 0.75f + b.x * 0.25f, a.y * 0.75f + b.y * 0.25f});
                cut.push_back({a.x * 0.25f + b.x * 0.75f, a.y * 0.25f + b.y * 0.75f});
            }
            points = std::move(cut);
        }
        std::vector<ImVec2> on;
        for (ImVec2 p : points) on.push_back(At({left ? -p.x : p.x, p.y}));
        if (line > 0)
            list_->AddPolyline(on.data(), int(on.size()), color, ImDrawFlags_Closed, Size(line));
        else
            list_->AddConcavePolyFilled(on.data(), int(on.size()), color);
    }

private:
    ImDrawList* list_;
    ImVec2 center_;
    float scale_;
};

void Stroke(ImDrawList* list, const std::vector<shapes::Line>& strokes, float line, ImU32 color) {
    for (const shapes::Line& stroke : strokes) {
        std::vector<ImVec2> on;
        for (shapes::Point p : stroke) on.emplace_back(p.x, p.y);
        list->AddPolyline(on.data(), int(on.size()), color, 0, line);
    }
}

void Write(ImDrawList* list, std::string_view text, ImVec2 middle, float height, float line, ImU32 color) {
    Stroke(list, stroke_letters::Lines(text, {middle.x, middle.y}, height), line, color);
}

struct Face {
    char letter;
    ImVec2 at;
    ImU32 color;
};
constexpr Face kFaces[] = {{'A', kA, IM_COL32(112, 196, 72, 255)},
                           {'B', kB, IM_COL32(226, 70, 60, 255)},
                           {'X', kX, IM_COL32(66, 140, 236, 255)},
                           {'Y', kY, IM_COL32(244, 194, 46, 255)}};

ImU32 Faded(ImU32 color, float alpha) {
    return (color & 0xFFFFFF) | ImU32(float(color >> IM_COL32_A_SHIFT) * alpha) << IM_COL32_A_SHIFT;
}

// one of a PlayStation controller's signs, unit long from its middle
void Symbol(ImDrawList* list, std::string_view id, ImVec2 at, float unit, float line, ImU32 color) {
    std::vector<shapes::Line> strokes = pad_symbols::Strokes(id);
    for (shapes::Line& stroke : strokes)
        for (shapes::Point& p : stroke) p = {at.x + p.x * unit, at.y + p.y * unit};
    Stroke(list, strokes, line, color);
}
ImU32 SymbolColor(std::string_view id, float alpha = 1) {
    uint32_t rgb = pad_symbols::Color(id);
    return Color(int(rgb >> 16), int(rgb >> 8 & 255), int(rgb & 255), alpha);
}

// two windows one over the other
void ViewIcon(ImDrawList* list, ImVec2 at, float size, float line, ImU32 color, ImU32 behind) {
    float s = size * 0.36f, d = size * 0.16f;
    list->AddRect({at.x - s - d, at.y - s - d}, {at.x + s - d, at.y + s - d}, color, 0, 0, line);
    list->AddRectFilled({at.x - s + d, at.y - s + d}, {at.x + s + d, at.y + s + d}, behind);
    list->AddRect({at.x - s + d, at.y - s + d}, {at.x + s + d, at.y + s + d}, color, 0, 0, line);
}

void MenuIcon(ImDrawList* list, ImVec2 at, float size, float line, ImU32 color) {
    for (int i = -1; i <= 1; i++) {
        float y = at.y + float(i) * size * 0.32f;
        list->AddLine({at.x - size * 0.5f, y}, {at.x + size * 0.5f, y}, color, line);
    }
}

void Shoulders(const Pen& pen, bool left) {
    // the trigger, and the bumper before it
    const std::vector<ImVec2> trigger = {{58, -80}, {58, -116}, {70, -132}, {92, -130}, {103, -112}, {106, -80}};
    pen.Shape(trigger, left, Gray(44));
    pen.Shape(trigger, left, Gray(104), 1.2f);
    // both end short of the shoulder: past it they would hang out of the body
    const std::vector<ImVec2> bumper = {{34, -78},  {40, -104}, {72, -107}, {100, -104},
                                        {115, -90}, {112, -70}, {90, -70}};
    pen.Shape(bumper, left, Gray(62));
    pen.Shape(bumper, left, Gray(128), 1.2f);
}

void Stick(const Pen& pen, ImVec2 at) {
    pen.Disc(at, kStickRing, Gray(15));
    pen.Ring(at, kStickRing, Gray(92), 1.2f);
    pen.Disc({at.x, at.y + 1.5f}, kStickRadius, Gray(8));
    pen.Disc(at, kStickRadius, Gray(58));
    // the notched rim
    for (int i = 0; i < 40; i++) {
        float a = float(i) * 0.15708f;
        ImVec2 way{std::cos(a), std::sin(a)};
        pen.List()->AddLine(pen.At({at.x + way.x * 21.5f, at.y + way.y * 21.5f}),
                            pen.At({at.x + way.x * 24.2f, at.y + way.y * 24.2f}), Gray(30), pen.Size(0.9f));
    }
    for (int i = 0; i < 5; i++) pen.Disc({at.x, at.y + float(i) * 0.5f}, 20 - float(i) * 2.6f, Gray(40 - i * 4));
    pen.Ring(at, 20, Gray(74), 1);
}

void Cross(const Pen& pen) {
    pen.Disc(kDpad, kDpadRadius, Gray(15));
    pen.Ring(kDpad, kDpadRadius, Gray(92), 1.2f);
    for (int i = 0; i < 4; i++) pen.Disc({kDpad.x, kDpad.y + float(i) * 0.4f}, 28 - float(i) * 3.5f, Gray(44 - i * 5));
    constexpr float kHalfWidth = 8;
    for (auto [grow, level] : {std::pair{0.0f, 124}, std::pair{1.3f, 74}}) {
        float arm = kDpadArm - grow, half = kHalfWidth - grow;
        pen.Box({kDpad.x - half, kDpad.y - arm}, {kDpad.x + half, kDpad.y + arm}, Gray(level), 2);
        pen.Box({kDpad.x - arm, kDpad.y - half}, {kDpad.x + arm, kDpad.y + half}, Gray(level), 2);
    }
}

}  // namespace

void Draw(ImDrawList* list, ImVec2 center, float scale) {
    Pen pen(list, center, scale);
    for (bool left : {true, false}) Shoulders(pen, left);
    constexpr int kLayers = 9;  // lighter towards the middle and up, as if lit from above
    pen.Body(1.0f, {0, 0}, Gray(30));
    for (int i = 1; i < kLayers; i++) pen.Body(1.0f - float(i) * 0.02f, {0, float(-i) * 0.8f}, Gray(30 + i * 2, 0.55f));
    pen.Body(1.0f, {0, 0}, Gray(136), 1.6f);

    // the middle button, plain
    pen.Disc({0, -72}, 12.5f, Gray(12));
    pen.Disc({0, -72}, 10.5f, Gray(196));
    pen.Disc({0, -72}, 7, Gray(226));

    Stick(pen, kLeftStick);
    Stick(pen, kRightStick);
    Cross(pen);
    for (ImVec2 at : {kView, kMenu}) {
        pen.Disc(at, 8.6f, Gray(12));
        pen.Disc(at, 7.6f, Gray(70));
    }
    const bool symbols = pad_signs::PlayStation();
    if (symbols) {
        Symbol(list, "back", pen.At(kView), pen.Size(8.6f), pen.Size(1.2f), Gray(224));
        Symbol(list, "start", pen.At(kMenu), pen.Size(8.6f), pen.Size(1.2f), Gray(224));
    } else {
        ViewIcon(list, pen.At(kView), pen.Size(6.5f), pen.Size(1), Gray(224), Gray(70));
        MenuIcon(list, pen.At(kMenu), pen.Size(7), pen.Size(1.2f), Gray(224));
    }
    pen.Box({-5, -24}, {5, -18}, Gray(84), 3);  // share

    for (const Face& f : kFaces) {
        pen.Disc(f.at, kButtonRadius + 1.6f, Gray(10));
        pen.Disc(f.at, kButtonRadius, Gray(38));
        pen.Ring(f.at, kButtonRadius - 0.8f, Gray(78), 1);
        const char id[] = {char(f.letter + 0x20), 0};
        if (symbols)
            Symbol(list, id, pen.At(f.at), pen.Size(kButtonRadius), pen.Size(1.8f), SymbolColor(id));
        else
            Write(list, {&f.letter, 1}, pen.At(f.at), pen.Size(11.5f), pen.Size(2.1f), f.color);
    }
}

ImVec2 PartOf(std::string_view id) {
    constexpr float kArm = 17;  // of the directional pad, to the middle of one
    constexpr std::pair<std::string_view, ImVec2> kParts[] = {{"a", kA},
                                                              {"b", kB},
                                                              {"x", kX},
                                                              {"y", kY},
                                                              {"white", kLeftBumper},
                                                              {"black", kRightBumper},
                                                              {"left_trigger", {kLeftTrigger.x, kLeftTrigger.y - 4}},
                                                              {"right_trigger", {kRightTrigger.x, kRightTrigger.y - 4}},
                                                              {"back", kView},
                                                              {"start", kMenu},
                                                              {"dpad_up", {kDpad.x, kDpad.y - kArm}},
                                                              {"dpad_down", {kDpad.x, kDpad.y + kArm}},
                                                              {"dpad_left", {kDpad.x - kArm, kDpad.y}},
                                                              {"dpad_right", {kDpad.x + kArm, kDpad.y}}};
    for (auto [name, at] : kParts)
        if (id == name) return at;
    return id.starts_with("left") ? kLeftStick : kRightStick;
}

void Sign(ImDrawList* list, std::string_view id, ImVec2 middle, float height, float alpha) {
    ImU32 light = Gray(236, alpha), dark = Gray(44, alpha), edge = Gray(150, alpha);
    float r = height / 2, line = std::max(height * 0.055f, 1.0f);
    auto plate = [&](float wide, float round, ImDrawFlags corners) {
        ImVec2 from{middle.x - wide / 2, middle.y - height * 0.36f}, to{middle.x + wide / 2, middle.y + height * 0.36f};
        list->AddRectFilled(from, to, dark, round, corners);
        list->AddRect(from, to, edge, round, corners, line);
    };
    const bool symbols = pad_signs::PlayStation();
    if (symbols && (id.size() == 1 || id == "back" || id == "start")) {
        list->AddCircleFilled(middle, r * 0.94f, dark, 40);
        list->AddCircle(middle, r * 0.90f, edge, 40, line);
        return Symbol(list, id, middle, r * 0.94f, height * 0.075f, SymbolColor(id, alpha));
    }
    if (id.size() == 1) {
        for (const Face& f : kFaces) {
            if (f.letter != id[0] - 0x20) continue;
            list->AddCircleFilled(middle, r * 0.94f, Faded(f.color, alpha), 40);
            Write(list, {&f.letter, 1}, middle, height * 0.48f, height * 0.095f, Gray(16, alpha));
        }
        return;
    }
    if (id == "left_trigger" || id == "right_trigger") {
        plate(height * 1.12f, height * 0.34f, ImDrawFlags_RoundCornersTop);
        std::string_view name = symbols ? id[0] == 'l' ? "L2" : "R2" : id[0] == 'l' ? "LT" : "RT";
        return Write(list, name, middle, height * 0.36f, height * 0.075f, light);
    }
    if (id == "white" || id == "black") {
        bool left = id == "white";
        plate(height * 1.20f, height * 0.28f, left ? ImDrawFlags_RoundCornersLeft : ImDrawFlags_RoundCornersRight);
        return Write(list,
                     symbols ? left ? "L1" : "R1"
                     : left  ? "LB"
                             : "RB",
                     middle, height * 0.36f, height * 0.075f, light);
    }
    if (id == "back" || id == "start") {
        list->AddCircleFilled(middle, r * 0.88f, dark, 40);
        list->AddCircle(middle, r * 0.88f, edge, 40, line);
        if (id == "back") return ViewIcon(list, middle, height * 0.46f, height * 0.06f, light, dark);
        return MenuIcon(list, middle, height * 0.44f, height * 0.08f, light);
    }
    if (id.starts_with("dpad")) {
        float arm = height * 0.46f, half = height * 0.155f;
        list->AddRectFilled({middle.x - half, middle.y - arm}, {middle.x + half, middle.y + arm}, Gray(96, alpha),
                            line);
        list->AddRectFilled({middle.x - arm, middle.y - half}, {middle.x + arm, middle.y + half}, Gray(96, alpha),
                            line);
        ImVec2 way = id == "dpad_up"     ? ImVec2{0, -1}
                     : id == "dpad_down" ? ImVec2{0, 1}
                     : id == "dpad_left" ? ImVec2{-1, 0}
                                         : ImVec2{1, 0};
        ImVec2 a{middle.x + way.x * half - way.y * half, middle.y + way.y * half - way.x * half},
            b{middle.x + way.x * arm + way.y * half, middle.y + way.y * arm + way.x * half};
        list->AddRectFilled({std::min(a.x, b.x), std::min(a.y, b.y)}, {std::max(a.x, b.x), std::max(a.y, b.y)},
                            Color(250, 163, 33, alpha), line);
        return;
    }
    // a stick, by its letter
    list->AddCircleFilled(middle, r * 0.92f, dark, 40);
    list->AddCircle(middle, r * 0.92f, edge, 40, line);
    list->AddCircle(middle, r * 0.66f, edge, 40, line * 0.8f);
    Write(list, id.starts_with("left") ? "L" : "R", middle, height * 0.34f, height * 0.085f, light);
}

}  // namespace gamepad_art
