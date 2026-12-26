#include "menu/pad_button.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "common/utf8.h"
#include "input/pad_signs.h"
#include "menu/game_font.h"
#include "menu/pad_symbols.h"
#include "menu/stroke_letters.h"

using namespace shapes;

namespace pad_button {

namespace {

constexpr uint32_t kRing = 0x3E3E40, kRim = 0x8C8C8A, kBody = 0x2A2A2C, kInk = 0xF2F2F2;
constexpr float kRingAlpha = 0.63f;
constexpr float kCapital = 19;        // of the menu face at its own size, height
constexpr float kWordHeight = 0.42f;  // of the plate's height

uint32_t Mix(uint32_t a, uint32_t b, float amount) {
    uint32_t out = 0;
    for (uint32_t shift = 0; shift < 24; shift += 8) {
        float from = float(a >> shift & 255), to = float(b >> shift & 255);
        out |= uint32_t(std::lround(from + (to - from) * amount)) << shift;
    }
    return out;
}

uint32_t Pixel(uint32_t rgb, float alpha) { return uint32_t(std::lround(alpha * 255)) << 24 | rgb; }

// every pixel of a part by its middle
template <class Color>
void Paint(key_cap::Picture& on, const Box& part, Color color) {
    int left = std::max(0, int(std::floor(part.left))), right = std::min(on.w, int(std::ceil(part.right)));
    int top = std::max(0, int(std::floor(part.top))), bottom = std::min(on.h, int(std::ceil(part.bottom)));
    for (int y = top; y < bottom; y++)
        for (int x = left; x < right; x++)
            on.pixels[size_t(y) * size_t(on.w) + size_t(x)] = color(Point{float(x) + 0.5f, float(y) + 0.5f});
}

// the console's: a glossy ball, lighter at its sides, and a letter with a dark edge. Colours as in the game's pictures
struct Ball {
    std::string_view control, letter;
    uint32_t shade, light, ink, edge;
    float stroke = 0.15f;  // half of how thick the letter is
};
constexpr Ball kBalls[] = {{"a", "A", 0x8FA840, 0xC9E858, 0xD0F548, 0x3E461C, 0.09f},
                           {"b", "B", 0xD83A3B, 0xF8706E, 0xF07C7C, 0x641D1C},
                           {"x", "X", 0x4596C8, 0x62C8F4, 0x3CB8F2, 0x1C3A50},
                           {"y", "Y", 0xE4A62C, 0xFABB4C, 0xFFCF18, 0x283C4C}};

// from the middle in its own size, and how thick the dark edge of the letters is there
constexpr float kLetter = 0.88f, kEdge = 0.13f;

uint32_t ConsoleBall(const std::string& control, Point p, float radius, const std::vector<Line>& letter) {
    float away = std::min(1.0f, std::hypot(p.x, p.y));
    for (const Ball& b : kBalls) {
        if (control != b.control) continue;
        float side = away > 0 ? p.x * p.x / (away * away) * std::min(1.0f, away * 1.3f) : 0;
        uint32_t rgb = Mix(b.shade, b.light, std::clamp(side * 0.85f + 0.15f - p.y * 0.10f, 0.0f, 1.0f));
        float distance = ToLetter(p, letter);
        rgb = Mix(rgb, b.edge, Covered((distance - b.stroke - kEdge) * radius));
        return Mix(rgb, b.ink, Covered((distance - b.stroke) * radius));
    }
    // black and white: a lens with a gleam across it. The console's have no letter; today's controllers have LB and RB in
    // their place, and a plain ball would say nothing to who holds one
    const bool white = control == "white";
    float gleam = std::exp(-std::pow((p.y + p.x * 0.35f - 0.05f) * 2.2f, 2.0f));
    const uint32_t lens = white ? Mix(0xCFC9BE, 0xFFFFFF, gleam) : Mix(0x322F2E, 0x686664, gleam);
    return Mix(lens, white ? kBody : kInk, Covered((ToLines(p, letter) - 0.095f) * radius));
}

uint32_t SymbolBall(const std::string& control, Point p, float radius, const std::vector<Line>& name) {
    uint32_t rgb = Mix(0x38383A, 0x606064, std::clamp(0.45f - p.y * 0.55f, 0.0f, 1.0f));
    if (!name.empty()) return Mix(rgb, kInk, Covered((ToLines(p, name) - 0.095f) * radius));
    return Mix(rgb, pad_symbols::Color(control), Covered((ToLines(p, pad_symbols::Strokes(control)) - 0.10f) * radius));
}

}  // namespace

void Round(key_cap::Picture& on, const std::string& control, Point middle, float radius, float ring) {
    const bool symbols = pad_signs::PlayStation();
    std::vector<Line> name;
    if (control == "white" || control == "black") {
        const bool left = control == "white";
        name = stroke_letters::Lines(symbols ? left ? "L1" : "R1" : left ? "LB" : "RB", {0, 0}, 0.72f);
    } else if (!symbols) {
        for (const Ball& b : kBalls)
            if (control == b.control) name = stroke_letters::Lines(b.letter, {0, 0}, kLetter);
    }
    const float whole = std::max(radius, ring) + 1;
    Paint(on, {middle.x - whole, middle.y - whole, middle.x + whole, middle.y + whole}, [&](Point at) {
        Point p{(at.x - middle.x) / radius, (at.y - middle.y) / radius};
        float away = std::hypot(at.x - middle.x, at.y - middle.y), ball = Covered(away - radius);
        float around = ring > radius ? Covered(away - ring) * kRingAlpha : 0;
        uint32_t rgb =
            ball > 0 ? symbols ? SymbolBall(control, p, radius, name) : ConsoleBall(control, p, radius, name) : 0;
        if (ring <= radius) return Pixel(ball > 0 ? rgb : kRing, ball);
        return Pixel(Mix(kRing, rgb, ball), around + (1 - around) * ball);
    });
}

void Trigger(key_cap::Picture& on, const Box& box, std::string_view name) {
    const float unit = (box.bottom - box.top) / 25;  // the game's own is as many pixels high
    const float high = 13 * unit, wide = box.right - box.left - 9 * unit;
    float stroke = 3.4f * unit, part = std::min(1.0f, wide / (stroke_letters::Width(name) * high + stroke));
    stroke *= part;
    Point middle{(box.left + box.right) / 2 + 0.8f * unit, box.top + 14.4f * unit};
    std::vector<Line> letters = stroke_letters::Lines(name, middle, high * part);
    auto bar = [](float at, float from, float to) {
        return std::clamp(std::min(at - from, to - at) + 0.5f, 0.0f, 1.0f);
    };
    Paint(on, box, [&](Point p) {
        float x = p.x - box.left, y = p.y - box.top, w = box.right - box.left;
        // two frames, open to the right and below
        float light = std::max({bar(x, 0, unit), bar(y, 0, unit),
                                std::min(bar(x, 2 * unit, 3 * unit), bar(y, 2 * unit, 99 * unit)),
                                std::min(bar(y, 2 * unit, 3 * unit), bar(x, 2 * unit, w - 3 * unit))});
        light = std::max(light, Covered(ToLetter(p, letters) - stroke / 2));
        return Pixel(Mix(0x000000, 0xFFFFFF, light), 1);
    });
}

key_cap::Picture Draw(const std::string& control, int size) {
    key_cap::Picture out{size, size, std::vector<uint32_t>(size_t(size) * size_t(size))};
    const float unit = float(size) / 32;  // the game's are 32 by 32
    if (control.ends_with("trigger")) {
        const bool symbols = pad_signs::PlayStation(), left = control.starts_with("left");
        Trigger(out, {0, 0, float(size), float(size)}, symbols ? left ? "L2" : "R2" : left ? "L" : "R");
    } else {
        Round(out, control, {16 * unit, 16 * unit}, 12 * unit, 15 * unit);
    }
    return out;
}

key_cap::Picture Plate(const std::string& word, int w, int h) {
    const std::u16string text = utf8::To16(word);
    const float high = float(h);
    game_font::Coverage ink{w, h, std::vector<float>(size_t(w) * size_t(h))};
    float scale = high * kWordHeight / kCapital, room = float(w) - high * 0.3f;
    float width = game_font::Width(game_font::Face::Menu, text, scale);
    if (width > room) scale *= room / width, width = room;
    game_font::Print(ink, game_font::Face::Menu, {(float(w) - width) / 2, high / 2 + kCapital * scale / 2}, scale,
                     text);
    key_cap::Picture out{w, h, std::vector<uint32_t>(size_t(w) * size_t(h))};
    Paint(out, {0, 0, float(w), high}, [&](Point p) {
        float distance = ToBox({p.x - float(w) / 2, p.y - high / 2}, float(w) / 2 - 1, high / 2 - 1, high * 0.26f);
        uint32_t rgb = Mix(kRim, kBody, Covered(distance + std::max(1.0f, high * 0.06f)));
        return Pixel(Mix(rgb, kInk, ink.amount[size_t(p.y) * size_t(w) + size_t(p.x)]), Covered(distance));
    });
    return out;
}

int WidthOf(const std::string& word, int h) {
    float scale = float(h) * kWordHeight / kCapital;
    float width = game_font::Width(game_font::Face::Menu, utf8::To16(word), scale);
    return std::max(h, int(std::ceil(width + 0.6f * float(h))));
}

}  // namespace pad_button
