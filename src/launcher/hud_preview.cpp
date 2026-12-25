#include "launcher/hud_preview.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <future>
#include <numbers>
#include <string>
#include <vector>
#include <wrl/client.h>

#include "common/hud.h"
#include "launcher/ui.h"
#include "launcher/window.h"
#include "menu/gauge_art.h"

using namespace launcher::ui;
using gauge_art::Gauge;
using Microsoft::WRL::ComPtr;

namespace launcher::hud_preview {

namespace {

// the options at one moment
struct Display {
    bool kmh, sharp, aligned, gauges, info, at_edge, keep_shape;
    uint32_t size, margin;  // percent
    bool operator==(const Display&) const = default;
};

Display Now() {
    return {hud::g_kmh,        hud::g_sharp, hud::g_map_aligned, hud::g_gauges, hud::g_race_info, hud::g_notice_at_edge,
            hud::g_keep_shape, hud::g_size,  hud::g_margin};
}

// how the option in question is best seen
struct View {
    const char* option;
    float closer = 1;  // than the picture would have it, for what is small there
    bool wide = false, notice = false;
};
constexpr View kViews[] = {{"SPEED UNIT", 1.9f}, {"KEEP SHAPE", 1, true}, {"SHARP DISPLAY", 2.9f},
                           {"DISPLAY SIZE"},     {"DISPLAY MARGIN"},      {"MAP ALIGNED", 1.9f},
                           {"GAUGES", 1.9f},     {"TIME AND POSITION"},   {"NOTICE AT EDGE", 1, false, true}};

const View* Find(const std::string& option) {
    auto view = std::ranges::find(kViews, option, &View::option);
    return view == std::end(kViews) ? nullptr : view;
}

constexpr ImVec4 kColor{0.96f, 0.62f, 0.04f, 1};  // the game's own for a new player
constexpr int kFine = 8, kCoarse = 1;

struct Dials {
    ComPtr<ID3D11ShaderResourceView> speed[2], revs;  // miles, kilometres
};
struct Drawn {
    std::vector<uint32_t> speed[2], revs;
};
Dials g_dials[2];  // as the console has them, and finer
std::future<Drawn> g_drawing[2];

// in the player's colour, for a DXGI_FORMAT_B8G8R8A8_UNORM. The console's are shown in fewer pixels than they are drawn
std::vector<uint32_t> Colored(const gauge_art::Picture& from) {
    std::vector<uint32_t> out(from.own.size());
    const float color[] = {kColor.z, kColor.y, kColor.x};
    for (size_t i = 0; i < out.size(); i++) {
        out[i] = from.own[i] & 0xFF000000;
        for (int c = 0; c < 3; c++) {
            uint32_t part = (from.own[i] >> c * 8 & 255) + uint32_t(color[c] * float(from.tint[i]));
            out[i] |= std::min(part, 255u) << c * 8;
        }
    }
    return out;
}

ComPtr<ID3D11ShaderResourceView> Upload(const std::vector<uint32_t>& pixels) {
    ComPtr<ID3D11ShaderResourceView> view;
    if (pixels.empty()) return view;
    UINT side = UINT(std::lround(std::sqrt(double(pixels.size()))));
    D3D11_TEXTURE2D_DESC desc{side, side, 0, 1, DXGI_FORMAT_B8G8R8A8_UNORM, {1, 0}};
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(window::Device()->CreateTexture2D(&desc, nullptr, &texture))) return view;
    window::Context()->UpdateSubresource(texture.Get(), 0, nullptr, pixels.data(), side * 4, 0);
    if (SUCCEEDED(window::Device()->CreateShaderResourceView(texture.Get(), nullptr, &view)))
        window::Context()->GenerateMips(view.Get());
    return view;
}

const Dials* Get(bool sharp) {
    Dials& dials = g_dials[sharp];
    if (dials.revs) return &dials;
    std::future<Drawn>& drawing = g_drawing[sharp];
    if (!drawing.valid()) {
        drawing = std::async(std::launch::async, [sharp] {
            int finer = sharp ? kFine : kCoarse;
            Drawn out;
            for (bool metric : {false, true})
                out.speed[metric] = Colored(gauge_art::Draw(Gauge::Speed175, finer, metric));
            out.revs = Colored(gauge_art::Draw(Gauge::Revs6, finer, false));
            return out;
        });
    }
    if (drawing.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return nullptr;
    Drawn drawn = drawing.get();
    for (int i = 0; i < 2; i++) dials.speed[i] = Upload(drawn.speed[i]);
    dials.revs = Upload(drawn.revs);
    return dials.revs ? &dials : nullptr;
}

// places in the game's own units, 480 to the picture's height, from the corner a part is held at
struct Place {
    ImVec2 from, to;
    float unit, wide;  // pixels for one of the units, and how much wider everything is
    ImVec2 margin;
    ImVec2 At(float right, float down, float x, float y) const {  // the corner, 0 or 1, and inwards from it
        ImVec2 corner{from.x + (to.x - from.x) * right, from.y + (to.y - from.y) * down};
        return {corner.x + (right > 0 ? -1.0f : 1.0f) * (margin.x + x * unit * wide),
                corner.y + (down > 0 ? -1.0f : 1.0f) * (margin.y + y * unit)};
    }
};

// part of one of the pictures of 128 by 128, its middle at a place
void Cut(ImDrawList* list, const Place& p, ID3D11ShaderResourceView* view, ImVec2 at, ImVec2 from, ImVec2 to,
         float scale) {
    ImVec2 half{(to.x - from.x) / 2 * p.unit * p.wide * scale, (to.y - from.y) / 2 * p.unit * scale};
    list->AddImage(view, {at.x - half.x, at.y - half.y}, at + half, {from.x / 128, from.y / 128},
                   {to.x / 128, to.y / 128}, Paint({1, 1, 1, 1}));
}

void Needle(ImDrawList* list, const Place& p, ImVec2 pivot, float degrees, float length, float width, ImU32 color) {
    float a = degrees * std::numbers::pi_v<float> / 180;
    ImVec2 way{std::sin(a), -std::cos(a)}, side{way.y, -way.x};
    auto at = [&](float along, float across) {
        return ImVec2{pivot.x + (way.x * along + side.x * across) * p.unit * p.wide,
                      pivot.y + (way.y * along + side.y * across) * p.unit};
    };
    list->AddQuadFilled(at(-7, -width), at(-7, width), at(length, width * 0.35f), at(length, -width * 0.35f), color);
    list->AddCircleFilled(pivot, width * 1.6f * p.unit, color, 24);
}

void Gauges(ImDrawList* list, const Place& p, const Display& d, float time) {
    const Dials* dials = Get(d.sharp);
    if (!dials) return;
    float pace = 0.55f + 0.16f * std::sin(time * 0.7f) + 0.03f * std::sin(time * 2.3f);  // of the dial
    float revs = 0.42f + 0.38f * (time * 0.45f - std::floor(time * 0.45f));
    ImVec2 speed = p.At(1, 1, 74, 51);
    // the pictures of the game are of 640 by 480, shown wider: a dial of 108 is one of 104 there
    constexpr float kScale = 0.96f;
    Cut(list, p, dials->speed[d.kmh].Get(), speed, {0.5f, 17}, {110, 127}, kScale);
    ImVec2 pivot{speed.x - 0.05f * p.unit * p.wide, speed.y + 4.4f * p.unit};
    Needle(list, p, pivot, -130 + 249 * pace, 36, 1.7f, Paint({0.02f, 0.02f, 0.02f, 1}));
    ImVec2 lower = p.At(1, 1, 72, 137);
    Cut(list, p, dials->revs.Get(), lower, {0.5f, 49.5f}, {78.5f, 127}, 0.76f);
    Needle(list, p, lower, -135 + 264 * revs, 20, 1.1f, Paint({0.95f, 0.95f, 0.95f, 1}));
    ImVec2 lamp = p.At(1, 1, 22, 98);
    Cut(list, p, dials->revs.Get(), lamp, {1, 2}, {40, 40}, 0.80f);
    Cut(list, p, dials->revs.Get(), lamp, {64, 19.5f}, {84.5f, 34}, 0.80f);
}

void Map(ImDrawList* list, const Place& p, const Display& d, float time) {
    ImVec2 middle = p.At(0, 1, 60, 63);
    float r = 53 * p.unit;
    auto oval = [&](float radius, ImVec4 color) {
        list->AddEllipseFilled(middle, {radius * p.wide, radius}, Paint(color), 0, 64);
    };
    oval(r + 3.5f * p.unit, {0.40f, 0.41f, 0.41f, 0.9f});
    oval(r + 1.2f * p.unit, kColor);
    oval(r, {0.015f, 0.06f, 0.065f, 1});
    // the streets move under the player, a few metres beside where they are as the console has them
    float aside = d.aligned ? 0.0f : 11.0f, run = std::fmod(time * 14, 44.0f);
    auto street = [&](ImVec2 a, ImVec2 b, float width) {  // cut at the edge of the round map
        ImVec2 way{b.x - a.x, b.y - a.y};
        float whole = way.x * way.x + way.y * way.y, middle_ = -(a.x * way.x + a.y * way.y) / whole;
        ImVec2 nearest{a.x + way.x * middle_, a.y + way.y * middle_};
        float left = 51.0f * 51 - nearest.x * nearest.x - nearest.y * nearest.y;
        if (left <= 0) return;
        float half = std::sqrt(left / whole);
        auto at = [&](float t) {
            return ImVec2{middle.x + (a.x + way.x * t) * p.unit * p.wide, middle.y + (a.y + way.y * t) * p.unit};
        };
        list->AddLine(at(middle_ - half), at(middle_ + half), Paint({0.62f, 0.63f, 0.60f, 1}), width * p.unit);
    };
    for (int i = -3; i < 3; i++) {
        float y = float(i) * 44 + run + 18 + aside * 0.6f;
        street({-60, y}, {60, y + 10}, i % 2 ? 5.0f : 3.4f);
    }
    street({-32 + aside, -60}, {-32 + aside, 60}, 3.4f);
    street({34 + aside, -60}, {30 + aside, 60}, 3.4f);
    street({aside, -60}, {aside, 60}, 7);
    auto dot = [&](float x, float y, ImVec4 color) {
        ImVec2 at{middle.x + x * p.unit * p.wide, middle.y + y * p.unit};
        list->AddCircleFilled(at, 4.6f * p.unit, Paint({0.05f, 0.03f, 0, 1}), 20);
        list->AddCircleFilled(at, 3.6f * p.unit, Paint(color), 20);
    };
    dot(0, -22, {1, 0.45f, 0.05f, 1});
    dot(0, -40, {1, 0.45f, 0.05f, 1});
    float u = p.unit, w = p.unit * p.wide;
    ImVec2 tip{middle.x, middle.y - 6 * u}, left{middle.x - 5 * w, middle.y + 9 * u}, right{middle.x + 5 * w, left.y};
    list->AddTriangleFilled(tip, right, left, Paint({0.25f, 1, 0.12f, 1}));
    list->AddTriangle(tip, right, left, Paint({0, 0.12f, 0, 1}), 1.2f * u);
}

void Info(ImDrawList* list, const Place& p, float time) {
    char text[16];
    float t = 61.4f + std::fmod(time, 60.0f);
    std::snprintf(text, sizeof(text), "%d:%05.2f", int(t) / 60, std::fmod(t, 60.0f));
    ImU32 color = Paint(kColor);
    WriteSized(list, p.At(1, 0, 64, 24), 34 * p.unit, color, text);
    WriteSized(list, p.At(1, 0, 78, 50), 15 * p.unit, Paint(kText), "POS");
    WriteSized(list, p.At(1, 0, 82, 72), 32 * p.unit, color, "2");
    WriteSized(list, p.At(1, 0, 56, 68), 18 * p.unit, Paint(kText), "/6");
}

void Notice(ImDrawList* list, const Place& p, const Display& d) {
    float left = d.at_edge ? p.from.x : p.from.x + (p.to.x - p.from.x) / 20;
    ImVec2 from{left, p.from.y + (p.to.y - p.from.y) * 0.36f}, to{left + 168 * p.unit * p.wide, from.y + 44 * p.unit};
    list->AddRectFilledMultiColor(from, to, Paint({0.03f, 0.14f, 0.42f, 0.95f}), Paint({0.05f, 0.30f, 0.72f, 0.95f}),
                                  Paint({0.04f, 0.22f, 0.58f, 0.95f}), Paint({0.02f, 0.10f, 0.32f, 0.95f}));
    list->AddRect(from, to, Paint({0.55f, 0.76f, 1, 0.8f}), 0, 0, 1.4f * p.unit);
    WriteSized(list, {(from.x + to.x) / 2, (from.y + to.y) / 2}, 19 * p.unit, Paint(kText), "CLUB RACE");
}

// The display over a plain backdrop: the picture it lies on is the game's alone to show
void Show(ImDrawList* list, const Display& d, const View& view, ImVec2 from, ImVec2 to, float time) {
    if (view.wide) {  // a 21:9 screen
        list->AddRectFilled(from, to, Paint({0.045f, 0.045f, 0.052f, 1}));
        float wide = (to.x - from.x) * 0.94f, high = wide * 27 / 64;
        ImVec2 middle{(from.x + to.x) / 2, (from.y + to.y) / 2};
        from = {std::round(middle.x - wide / 2), std::round(middle.y - high / 2)};
        to = {std::round(middle.x + wide / 2), std::round(middle.y + high / 2)};
        list->AddRectFilled({from.x - S(3), from.y - S(3)}, to + S(3, 3), Paint({0.26f, 0.26f, 0.28f, 1}), S(3));
    }
    ImU32 above = Paint({0.085f, 0.060f, 0.066f, 1}), below = Paint({0.030f, 0.030f, 0.036f, 1});
    list->AddRectFilledMultiColor(from, to, above, above, below, below);
    list->PushClipRect(from, to, true);
    float high = to.y - from.y, unit = high / 480;
    Place p{from, to, unit * view.closer, 1, {}};
    float margin = high / 20 * view.closer;
    if (view.closer <= 1) {
        p.unit *= float(d.size) / 100;
        margin *= float(d.margin) / 100;
    }
    if (!d.keep_shape) p.wide = std::max((to.x - from.x) / high / (16.0f / 9), 1.0f);
    p.margin = {margin * 16 / 9 * p.wide, margin};
    if (d.gauges) Gauges(list, p, d, time);
    Map(list, p, d, time);
    if (d.info && view.closer <= 1) Info(list, p, time);
    if (view.notice) Notice(list, p, d);
    list->PopClipRect();
}

struct State {
    std::string option;
    Display shown, before;
    double changed = -10;
};
State g;

}  // namespace

bool Has(const std::string& option) { return Find(option) != nullptr; }

void Draw(ImDrawList* list, const std::string& option, ImVec2 from, ImVec2 size) {
    const View* view = Find(option);
    if (!view) return;
    from = {std::round(from.x), std::round(from.y)};
    ImVec2 to{std::round(from.x + size.x), std::round(from.y + size.y)};
    double now = ImGui::GetTime();
    Display shown = Now();
    if (option != g.option) {
        g = {option, shown, shown};
    } else if (shown != g.shown) {
        g.before = g.shown;
        g.shown = shown;
        g.changed = now;
    }
    float time = float(now), t = float(now - g.changed) / 0.75f;
    if (t >= 1) return Show(list, g.shown, *view, from, to, time);
    float x = std::round(from.x + (to.x - from.x) * t * t * (3 - 2 * t));
    list->PushClipRect({x, from.y}, to, true);
    Show(list, g.before, *view, from, to, time);
    list->PopClipRect();
    list->PushClipRect(from, {x, to.y}, true);
    Show(list, g.shown, *view, from, to, time);
    list->PopClipRect();
    list->AddLine({x, from.y}, {x, to.y}, Paint(kAmber), S(2));
}

void Stop() {
    for (Dials& d : g_dials) d = {};
    for (std::future<Drawn>& f : g_drawing) f = {};
}

}  // namespace launcher::hud_preview
