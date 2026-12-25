#include "menu/gauge_art.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// needs what windows.h leaves out
#include <objidl.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>

using std::max, std::min;  // gdiplus.h expects those of windows.h
#include <gdiplus.h>

#pragma comment(lib, "gdiplus")

namespace gauge_art {

namespace {

using Gdiplus::PointF;

// 0 to 1: a grey of its own, how much of the player's colour, how solid
struct Ink {
    float own = 0, tint = 0, alpha = 1;
    float green = -1;  // for a red one, how much of it is green
};
constexpr Ink kBlack{};

// Everything is drawn twice, its own colours and then how much of the player's it takes, so that both blend alike
class Layer {
public:
    Layer(int finer, bool tint)
        : tint_(tint), bitmap_(kSide * finer, kSide * finer, PixelFormat32bppARGB), to_(&bitmap_) {
        to_.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        to_.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        to_.ScaleTransform(float(finer), float(finer));
    }

    Gdiplus::Color Of(const Ink& ink) const {
        auto part = [](float v) { return BYTE(std::lround(std::clamp(v, 0.0f, 1.0f) * 255)); };
        BYTE level = part(tint_ ? ink.tint : ink.own);
        if (ink.green < 0 || tint_) return {part(ink.alpha), level, level, level};
        return {part(ink.alpha), level, part(ink.green), 0};
    }
    void Disc(PointF at, float radius, const Ink& ink) {
        Gdiplus::SolidBrush brush(Of(ink));
        to_.FillEllipse(&brush, at.X - radius, at.Y - radius, radius * 2, radius * 2);
    }
    // from one ink to another across the disc
    void Shaded(PointF at, float radius, PointF from, const Ink& a, PointF to, const Ink& b) {
        Gdiplus::LinearGradientBrush brush(from, to, Of(a), Of(b));
        brush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
        to_.FillEllipse(&brush, at.X - radius, at.Y - radius, radius * 2, radius * 2);
    }
    // angles in degrees from the top, clockwise
    void Arc(PointF at, float radius, float width, float from, float to, const Ink& ink) {
        Gdiplus::Pen pen(Of(ink), width);
        to_.DrawArc(&pen, at.X - radius, at.Y - radius, radius * 2, radius * 2, from - 90, to - from);
    }
    void Line(PointF a, PointF b, float width, const Ink& ink) {
        Gdiplus::Pen pen(Of(ink), width);
        to_.DrawLine(&pen, a, b);
    }
    void Lines(const std::vector<PointF>& points, float width, const Ink& ink) {
        Gdiplus::Pen pen(Of(ink), width);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        to_.DrawLines(&pen, points.data(), INT(points.size()));
    }
    void Fill(const std::vector<PointF>& points, const Ink& ink) {
        Gdiplus::SolidBrush brush(Of(ink));
        to_.FillPolygon(&brush, points.data(), INT(points.size()));
    }
    // capitals and digits of this height around a middle, wide: stretched by; edge: an outline of this width
    void Text(PointF middle, float height, float wide, const std::wstring& text, bool heavy, const Ink& ink,
              float edge = 0, const Ink& edge_ink = {}) {
        Gdiplus::FontFamily black(L"Arial Black"), plain(L"Arial");
        const Gdiplus::FontFamily& family = heavy && black.IsAvailable() ? black : plain;
        constexpr float kSize = 100;
        Gdiplus::GraphicsPath path;
        path.AddString(text.c_str(), INT(text.size()), &family,
                       heavy && black.IsAvailable() ? Gdiplus::FontStyleRegular : Gdiplus::FontStyleBold, kSize,
                       PointF(0, 0), Gdiplus::StringFormat::GenericTypographic());
        Gdiplus::RectF box;
        path.GetBounds(&box);
        float scale = height / box.Height;
        Gdiplus::Matrix place(scale * wide, 0, 0, scale, middle.X - (box.X + box.Width / 2) * scale * wide,
                              middle.Y - (box.Y + box.Height / 2) * scale);
        path.Transform(&place);
        if (edge > 0) {
            Gdiplus::Pen pen(Of(edge_ink), edge * 2);
            pen.SetLineJoin(Gdiplus::LineJoinRound);
            to_.DrawPath(&pen, &path);
        }
        Gdiplus::SolidBrush brush(Of(ink));
        to_.FillPath(&brush, &path);
    }
    std::vector<uint32_t> Pixels() {
        INT side = INT(bitmap_.GetWidth());
        std::vector<uint32_t> out(size_t(side) * size_t(side));
        Gdiplus::BitmapData data{UINT(side), UINT(side), side * 4, PixelFormat32bppARGB, out.data(), 0};
        Gdiplus::Rect all(0, 0, side, side);
        bitmap_.LockBits(&all, Gdiplus::ImageLockModeRead | Gdiplus::ImageLockModeUserInputBuf, PixelFormat32bppARGB,
                         &data);
        bitmap_.UnlockBits(&data);
        return out;
    }

private:
    bool tint_;
    Gdiplus::Bitmap bitmap_;
    Gdiplus::Graphics to_;
};

PointF Around(PointF at, float radius, float angle) {
    float a = angle * std::numbers::pi_v<float> / 180;
    return {at.X + radius * std::sin(a), at.Y - radius * std::cos(a)};
}

// the needle does not turn around the dial's middle: where, on a circle around that, it points to
PointF Pointed(PointF pivot, float angle, PointF middle, float radius) {
    PointF to = Around({0, 0}, 1, angle), from{pivot.X - middle.X, pivot.Y - middle.Y};
    float along = from.X * to.X + from.Y * to.Y;
    float length = -along + std::sqrt(along * along - from.X * from.X - from.Y * from.Y + radius * radius);
    return {pivot.X + to.X * length, pivot.Y + to.Y * length};
}

PointF Between(PointF a, PointF b, float amount) { return {a.X + (b.X - a.X) * amount, a.Y + (b.Y - a.Y) * amount}; }

// marks from the edge inwards, at the number'th of so many steps over the needle's way
struct Scale {
    PointF middle, pivot;
    float radius, first, last;
    PointF At(float part) const { return Pointed(pivot, first + (last - first) * part, middle, radius); }
    void Mark(Layer& to, float part, float length, float width, const Ink& ink) const {
        PointF edge = At(part);
        to.Line(edge, Between(edge, middle, length / radius), width, ink);
    }
};

void DrawSpeed(Layer& to, int end, bool metric) {
    const PointF kRing{55.3f, 71.8f}, kFace{53.4f, 71.5f};
    constexpr float kFaceRadius = 45.8f;
    // the case: a thin ring, thick at the lower right
    to.Arc(kRing, 52.9f, 1.3f, 180, 440, {.own = 0.36f});
    to.Arc(kRing, 53.6f, 0.4f, 180, 440, {.own = 0.1f, .alpha = 0.7f});
    for (int i = 0; i < 105; i++) {
        float light = std::exp(-float(i) / 9.0f);
        float from = 76 + float(i);
        to.Arc(kRing, 50.4f, 7, from, from + 1.4f, {.own = 0.14f + 0.55f * light});
        to.Arc(kRing, 52.4f, 1.6f, from, from + 1.4f, {.own = 0.32f + 0.4f * light});
    }
    // the face, lit from the upper left, darker towards its edge
    to.Disc(kFace, kFaceRadius + 0.8f, {.tint = 0.18f});
    to.Disc(kFace, kFaceRadius, {.tint = 0.5f});
    for (int i = 0; i < 12; i++) {
        float in = float(i) / 11;
        float level = 0.55f + 0.45f * std::sqrt(in);
        to.Shaded(kFace, kFaceRadius - 0.8f - in * 5.5f, {30, 40}, {.tint = level}, {84, 104}, {.tint = level * 0.72f});
    }
    to.Arc(kFace, 16, 4.6f, -135, 84, {.tint = 0.62f});
    to.Arc(kFace, 16, 4.6f, 90, 128, {.tint = 0.28f});

    const Scale scale{kFace, {55.2f, 76.5f}, 44.2f, -130, 119};
    int labels = end / 25;
    constexpr int kSmall = 5;
    for (int i = 0; i <= labels * kSmall; i++) {
        bool major = i % kSmall == 0;
        scale.Mark(to, float(i) / float(labels * kSmall), major ? 4.2f : 2.4f, major ? 1.5f : 0.6f,
                   {.tint = major ? 0.0f : 0.3f});
    }
    int step = metric ? int(std::lround(25 * kMetricEnds)) : 25;
    bool many = labels > 8;
    for (int i = 0; i <= labels; i++) {
        PointF at = scale.At(float(i) / float(labels));
        std::wstring text = std::to_wstring(i * step);
        // the longer ones further in at the sides, where they are as wide as the way there
        float aside = std::abs(at.X - kFace.X) / scale.radius;
        float in = 9.6f + 1.9f * float(text.size() - 1) * aside;
        to.Text(Between(at, kFace, in / scale.radius), many ? 6.3f : 7, 0.86f, text, true, {.own = 1}, 1.1f,
                {.tint = 0.26f});
    }
    to.Text({kFace.X, 107.4f}, 6.4f, 1, metric ? L"KM/H" : L"M/H", true, kBlack, 0.8f, {.tint = 0.86f});
    // the needle the game cuts out, and its middle
    to.Fill({{119.7f, 76}, {120.3f, 76}, {121.1f, 116}, {118.9f, 116}}, kBlack);
    to.Fill({{118.2f, 113}, {121.8f, 113}, {121.8f, 122.5f}, {118.2f, 122.5f}}, kBlack);
    to.Disc({120, 115}, 3.8f, kBlack);
    to.Disc({120, 115}, 1.9f, {.tint = 1});
    to.Fill({{117.5f, 11}, {118.5f, 11}, {119.4f, 48}, {116.6f, 48}}, kBlack);
    to.Fill({{114.4f, 47.5f}, {121.6f, 47.5f}, {121.6f, 54}, {120, 54}, {120, 59}, {116, 59}, {116, 54}, {114.4f, 54}},
            kBlack);
}

// the gears' letters, of straight lines and leaning over, in a box from 0 to 1 with y down
struct Gear {
    float x, y;
    std::vector<std::vector<PointF>> lines;
};
const std::vector<Gear>& Gears() {
    static const std::vector<Gear> gears = {
        {45, 2, {{{0, 1}, {0, 0}, {1, 0}, {1, 0.5f}, {0.2f, 0.5f}, {0.95f, 1}}}},
        {65, 2, {{{0, 1}, {0, 0}, {1, 0}, {1, 1}}}},
        {86, 2, {{{0.55f, 0}, {0.55f, 1}}}},
        {107, 2, {{{0, 0}, {1, 0}, {1, 0.5f}, {0, 0.5f}, {0, 1}, {1, 1}}}},
        {45, 21, {{{0, 0}, {1, 0}, {1, 1}, {0, 1}}, {{0.2f, 0.5f}, {1, 0.5f}}}},
        {66, 21, {{{0, 0}, {0, 0.5f}, {1, 0.5f}}, {{1, 0}, {1, 1}}}},
        {87, 21, {{{1, 0}, {0, 0}, {0, 0.5f}, {1, 0.5f}, {1, 1}, {0, 1}}}},
        {107, 21, {{{1, 0}, {0, 0}, {0, 1}, {1, 1}, {1, 0.5f}, {0, 0.5f}}}},
        {107, 41, {{{0, 0}, {1, 0}, {1, 1}}}},
    };
    return gears;
}

void DrawRevs(Layer& to, int end) {
    const PointF kMiddle{39.5f, 88.4f};
    constexpr float kFaceRadius = 35;
    // the case, bright at the right
    to.Shaded(kMiddle, 38.6f, {2, 70}, {.own = 0.32f}, {76, 90}, {.own = 0.85f});
    to.Shaded(kMiddle, 37.2f, {10, 60}, {.own = 0.72f}, {70, 116}, {.own = 0.42f});
    to.Disc(kMiddle, kFaceRadius + 0.4f, {.own = 0.02f});
    // its glass lets a little through on the console, too
    to.Shaded(kMiddle, kFaceRadius, {20, 100}, {.own = 0.04f}, {72, 74}, {.own = 0.2f});
    to.Arc(kMiddle, 15, 1.7f, -135, 90, {.tint = 0.86f});
    to.Arc(kMiddle, 15, 2.2f, 95, 132, {.own = 0.86f, .green = 0.1f});

    bool pairs = end == 16;  // whose last mark has no number
    const Scale scale{kMiddle, kMiddle, 34, -135.5f, end == 10 ? 135.0f : 129.5f};
    int labels = pairs ? 8 : end;
    int steps = end == 6 ? 10 : 5;
    for (int i = 0; i <= labels * steps; i++) {
        bool major = i % steps == 0;
        Ink ink = !major ? Ink{.tint = 0.55f} : end == 10 ? Ink{.tint = 0.86f} : Ink{.own = 0.78f};
        scale.Mark(to, float(i) / float(labels * steps), major ? 4.4f : 2.2f, major ? 0.9f : 0.6f, ink);
    }
    for (int i = 0; i <= labels - pairs; i++) {
        PointF at = scale.At(float(i) / float(labels));
        std::wstring text = std::to_wstring(pairs ? i * 2 : i);
        float in = 9.6f + (text.size() > 1 ? 1.2f : 0);
        to.Text(Between(at, kMiddle, in / scale.radius), labels > 6 ? 6.2f : 7, 1.05f, text, false, {.own = 0.88f});
    }
    to.Text({kMiddle.X + 1, 112}, 5.2f, 1.25f, L"RPM", true, {.own = 0.85f});

    // the gear: its lamp, then what is written on it
    const PointF kLamp{20.3f, 21};
    to.Disc(kLamp, 19, {.own = 0.14f});
    to.Shaded(kLamp, 15.6f, {8, 10}, {.tint = 1}, {35, 30}, {.tint = 0.8f});
    to.Arc(kLamp, 14.6f, 1.4f, 55, 125, {.own = 0.25f, .tint = 0.75f, .alpha = 0.55f});
    for (const Gear& gear : Gears()) {
        constexpr float kWide = 13, kHigh = 11.5f, kLean = 3;
        for (const auto& line : gear.lines) {
            std::vector<PointF> points;
            for (PointF p : line)
                points.emplace_back(gear.x + 0.6f + p.X * kWide + (1 - p.Y) * kLean, gear.y + 0.4f + p.Y * kHigh);
            to.Lines(points, 1.9f, kBlack);
        }
    }
    to.Fill({{109.8f, 55.5f}, {114.8f, 65.5f}, {109.8f, 63.2f}, {104.8f, 65.5f}}, {.own = 1, .green = 0.31f});
    to.Disc({111, 78}, 4, {.tint = 1});
    // the needle
    constexpr Ink kNeedle{.own = 0.93f};
    to.Fill({{110.1f, 92}, {110.5f, 92}, {111.4f, 114}, {109.2f, 114}}, kNeedle);
    to.Fill({{108.7f, 116}, {111.9f, 116}, {111.5f, 122.8f}, {109.1f, 122.8f}}, kNeedle);
    to.Disc({110.3f, 115.6f}, 3, kNeedle);
    to.Disc({110.3f, 115.6f}, 1.1f, {.own = 0.1f});
}

}  // namespace

Picture Draw(Gauge gauge, int finer, bool metric) {
    static const ULONG_PTR started = [] {
        ULONG_PTR token = 0;
        Gdiplus::GdiplusStartupInput input;
        Gdiplus::GdiplusStartup(&token, &input, nullptr);
        return token;
    }();
    if (!started) return {};
    constexpr int kEnds[] = {175, 200, 250, 6, 9, 10, 16};
    int end = kEnds[size_t(gauge)];
    Picture out{.side = kSide * finer};
    for (bool tint : {false, true}) {
        Layer layer(finer, tint);
        if (IsSpeed(gauge))
            DrawSpeed(layer, end, metric);
        else
            DrawRevs(layer, end);
        std::vector<uint32_t> pixels = layer.Pixels();
        if (!tint) {
            out.own = std::move(pixels);
            continue;
        }
        out.tint.resize(pixels.size());
        std::transform(pixels.begin(), pixels.end(), out.tint.begin(), [](uint32_t p) { return uint8_t(p); });
    }
    return out;
}

}  // namespace gauge_art
