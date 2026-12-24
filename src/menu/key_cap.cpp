#include "menu/key_cap.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string_view>

#include "menu/button_label.h"
#include "menu/game_font.h"

namespace key_cap {

namespace {

struct Point {
    float x, y;
};
using Line = std::vector<Point>;

// signs of the long keys, in a square from -1 to 1 with y down
struct Sign {
    const char* key;
    std::vector<Line> lines;
};
const std::vector<Sign>& Signs() {
    static const std::vector<Sign> signs = {
        {"up", {{{0, 0.5f}, {0, -0.5f}}, {{-0.4f, -0.1f}, {0, -0.5f}, {0.4f, -0.1f}}}},
        {"down", {{{0, -0.5f}, {0, 0.5f}}, {{-0.4f, 0.1f}, {0, 0.5f}, {0.4f, 0.1f}}}},
        {"left", {{{0.5f, 0}, {-0.5f, 0}}, {{-0.1f, -0.4f}, {-0.5f, 0}, {-0.1f, 0.4f}}}},
        {"right", {{{-0.5f, 0}, {0.5f, 0}}, {{0.1f, -0.4f}, {0.5f, 0}, {0.1f, 0.4f}}}},
        {"enter", {{{0.5f, -0.5f}, {0.5f, 0.15f}, {-0.5f, 0.15f}}, {{-0.15f, -0.2f}, {-0.5f, 0.15f}, {-0.15f, 0.5f}}}},
        {"space", {{{-0.6f, -0.1f}, {-0.6f, 0.25f}, {0.6f, 0.25f}, {0.6f, -0.1f}}}},
        {"tab", {{{-0.6f, 0}, {0.35f, 0}}, {{0, -0.35f}, {0.35f, 0}, {0, 0.35f}}, {{0.6f, -0.4f}, {0.6f, 0.4f}}}},
        {"backspace",
         {{{-0.65f, 0}, {-0.25f, -0.4f}, {0.65f, -0.4f}, {0.65f, 0.4f}, {-0.25f, 0.4f}, {-0.65f, 0}},
          {{0, -0.17f}, {0.34f, 0.17f}},
          {{0.34f, -0.17f}, {0, 0.17f}}}},
        {"shift",
         {{{0, -0.55f},
           {-0.55f, 0},
           {-0.24f, 0},
           {-0.24f, 0.45f},
           {0.24f, 0.45f},
           {0.24f, 0},
           {0.55f, 0},
           {0, -0.55f}}}},
    };
    return signs;
}

constexpr float kMouseWidth = 0.42f, kMouseHeight = 0.62f;

struct Word {
    const char* key;
    const char16_t* text;
};
// as keyboards everywhere shorten them
const Word kWords[] = {{"insert", u"Ins"},    {"delete", u"Del"}, {"pageup", u"PgUp"}, {"pagedown", u"PgDn"},
                       {"capslock", u"Caps"}, {"multiply", u"*"}, {"add", u"+"},       {"subtract", u"-"},
                       {"decimal", u"."},     {"divide", u"/"},   {"escape", u"Esc"},  {"mouse_4", u"M4"},
                       {"mouse_5", u"M5"},    {"lctrl", u"Ctrl"}, {"rctrl", u"Ctrl"},  {"grave", u"'"}};

const std::vector<Line>* SignOf(const std::string& key) {
    std::string_view name = key == "lshift" || key == "rshift" ? "shift" : std::string_view(key);
    for (const Sign& s : Signs())
        if (name == s.key) return &s.lines;
    return nullptr;
}

std::u16string ShortName(const std::string& key) {
    for (const Word& w : kWords)
        if (key == w.key) return w.text;
    if (key.starts_with("num")) return u"N" + std::u16string(1, char16_t(key.back()));
    return button_label::Key(key);
}

float ToSegment(Point p, Point a, Point b) {
    float dx = b.x - a.x, dy = b.y - a.y, length = dx * dx + dy * dy;
    float t = length > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length, 0.0f, 1.0f) : 0;
    return std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy);
}

// to the edge of a box around the middle, negative inside
float ToBox(Point p, float half_w, float half_h, float radius) {
    float x = std::abs(p.x) - half_w + radius, y = std::abs(p.y) - half_h + radius;
    return std::hypot(std::max(x, 0.0f), std::max(y, 0.0f)) + std::min(std::max(x, y), 0.0f) - radius;
}

float ToMouse(Point p, std::string_view button) {
    constexpr float kLine = 0.07f;
    float body = ToBox(p, kMouseWidth, kMouseHeight, kMouseWidth), out = std::abs(body) - kLine;
    float split = -0.08f;  // the buttons end there
    out = std::min(out, std::max(std::abs(p.y - split) - kLine, body));
    float pressed = 1;
    if (button == "mouse_left") pressed = std::max({body, p.y - split, p.x});
    if (button == "mouse_right") pressed = std::max({body, p.y - split, -p.x});
    if (button == "mouse_middle") pressed = ToSegment(p, {0, -0.42f}, {0, -0.25f}) - 0.12f;
    return std::min(out, pressed);
}

float Covered(float distance) { return std::clamp(0.5f - distance, 0.0f, 1.0f); }  // of a pixel, by one in pixels

using Legend = game_font::Coverage;

// the picture's middle, a little up: the cap's front is below
constexpr float kFront = 0.09f;

void PutSign(Legend& to, const std::string& key) {
    const std::vector<Line>* lines = SignOf(key);
    float unit = float(to.h) * 0.46f;
    for (int y = 0; y < to.h; y++) {
        for (int x = 0; x < to.w; x++) {
            Point p{(float(x) + 0.5f - float(to.w) / 2) / unit,
                    (float(y) + 0.5f - float(to.h) * (0.5f - kFront / 2)) / unit};
            float distance = lines ? 1e9f : ToMouse(p, key);
            if (lines)
                for (const Line& line : *lines)
                    for (size_t i = 1; i < line.size(); i++)
                        distance = std::min(distance, ToSegment(p, line[i - 1], line[i]) - 0.085f);
            to.amount[size_t(y) * size_t(to.w) + size_t(x)] = Covered(distance * unit);
        }
    }
}

constexpr float kCapital = 19;                         // of the menu face at its own size, height
constexpr float kLegendHeight = 0.5f, kSides = 0.16f;  // of the cap's height

void PutText(Legend& to, std::u16string_view text) {
    float scale = float(to.h) * kLegendHeight / kCapital, room = float(to.w) - 2 * kSides * float(to.h);
    float width = game_font::Width(game_font::Face::Menu, text, scale);
    if (width > room) {
        scale *= room / width;
        width = room;
    }
    float base = float(to.h) * (0.5f - kFront / 2) + kCapital * scale / 2;
    game_font::Print(to, game_font::Face::Menu, {(float(to.w) - width) / 2, base}, scale, text);
}

uint32_t Grey(float level, float alpha) {
    auto part = [](float v) { return uint32_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 255)); };
    return part(alpha) << 24 | part(level) * 0x010101;
}

}  // namespace

int WidthOf(const std::string& key, int h) {
    float scale = float(h) * kLegendHeight / kCapital;
    float width = game_font::Width(game_font::Face::Menu, button_label::Key(key), scale);
    return std::max(h, int(std::ceil(width + 2.2f * kSides * float(h))));
}

Picture Draw(const std::string& key, int w, int h) {
    Legend legend{w, h, std::vector<float>(size_t(w) * size_t(h))};
    bool mouse = key == "mouse_left" || key == "mouse_right" || key == "mouse_middle";
    if (w == h && (mouse || SignOf(key)))
        PutSign(legend, key);
    else
        PutText(legend, w == h ? ShortName(key) : button_label::Key(key));
    Picture out{w, h, std::vector<uint32_t>(size_t(w) * size_t(h))};
    float size = float(h), rim = size * 0.045f, half_w = float(w) / 2 - 1, half_h = size / 2 - 1;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            Point p{float(x) + 0.5f - float(w) / 2, float(y) + 0.5f - size / 2};
            float cap = Covered(ToBox(p, half_w, half_h, size * 0.2f));
            float front = Covered(ToBox(p, half_w - rim, half_h - rim, size * 0.17f));
            float top = Covered(
                ToBox({p.x, p.y + size * kFront / 2}, half_w - rim, half_h - rim - size * kFront / 2, size * 0.17f));
            constexpr float kRim = 0.12f, kFrontGrey = 0.55f, kTopGrey = 0.93f, kInk = 0.1f;
            float level = kRim + (kFrontGrey - kRim) * front;
            level += (kTopGrey - level) * top;
            level += (kInk - level) * legend.amount[size_t(y) * size_t(w) + size_t(x)];
            out.pixels[size_t(y) * size_t(w) + size_t(x)] = Grey(level, cap);
        }
    }
    return out;
}

}  // namespace key_cap
