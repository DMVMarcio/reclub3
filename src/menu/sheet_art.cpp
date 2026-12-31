#include "menu/sheet_art.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace sheet_art {

namespace {

using gauge_art::Picture;

constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kSide = float(gauge_art::kSheetSide);

struct Point {
    float x, y;
};
float Away(Point p, Point from) { return std::hypot(p.x - from.x, p.y - from.y); }
float Blend(float a, float b, float t) { return a + (b - a) * std::clamp(t, 0.0f, 1.0f); }

// Measured in the console's pixels, as all here. Each shape says how much of a pixel it covers, from the way to its edge
class Sheet {
public:
    explicit Sheet(int finer, int side = gauge_art::kSheetSide) : finer_(finer) {
        out_.side = side * finer;
        out_.own.resize(size_t(out_.side) * size_t(out_.side));
        out_.tint.resize(out_.own.size());
    }
    // paint(point) puts over this pixel with Over()
    template <typename Paint>
    void Each(Paint paint) {
        for (int y = 0; y < out_.side; y++) {
            for (int x = 0; x < out_.side; x++) {
                own_ = tint_ = alpha_ = 0;
                paint(Point{(float(x) + 0.5f) / float(finer_), (float(y) + 0.5f) / float(finer_)});
                const size_t at = size_t(y) * size_t(out_.side) + size_t(x);
                const auto byte = [](float v) { return uint32_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 255)); };
                const float by = 1 / std::max(alpha_, 1e-4f);
                out_.own[at] = byte(alpha_) << 24 | byte(own_ * by) * 0x010101u;
                out_.tint[at] = uint8_t(byte(tint_ * by));
            }
        }
    }
    float Cover(float inside) const { return std::clamp(inside * float(finer_) + 0.5f, 0.0f, 1.0f); }
    float Between(float at, float from, float to) const { return Cover(at - from) * Cover(to - at); }
    void Over(float cover, float own, float tint, float alpha) {
        const float a = cover * alpha;
        own_ = own * a + own_ * (1 - a);
        tint_ = tint * a + tint_ * (1 - a);
        alpha_ = a + alpha_ * (1 - a);
    }
    // in the place of what is there
    void Put(float cover, float own, float tint, float alpha) {
        own_ = own * alpha * cover + own_ * (1 - cover);
        tint_ = tint * alpha * cover + tint_ * (1 - cover);
        alpha_ = alpha * cover + alpha_ * (1 - cover);
    }
    Picture Take() { return std::move(out_); }

private:
    int finer_;
    Picture out_;
    float own_ = 0, tint_ = 0, alpha_ = 0;  // of the pixel, the first two times its alpha
};

constexpr float kTintSolid = 0.79f;  // the alpha of the player's colour at its brightest: fainter where it is darker

// the ring's light goes around it, brightest at the lower left: by eighths of a turn from the right, clockwise
constexpr std::array<float, 8> kRim = {0.255f, 0.54f, 0.68f, 0.72f, 0.6f, 0.345f, 0.15f, 0.15f};
float Rim(Point p, Point middle) {
    float turn = std::atan2(p.y - middle.y, p.x - middle.x) / (2 * kPi) * float(kRim.size());
    if (turn < 0) turn += float(kRim.size());
    const size_t from = size_t(turn) % kRim.size();
    const float part = turn - std::floor(turn);
    return Blend(kRim[from], kRim[(from + 1) % kRim.size()], part * part * (3 - 2 * part));
}

float ToLine(Point p, Point a, Point b) {
    const float x = b.x - a.x, y = b.y - a.y;
    const float along = std::clamp(((p.x - a.x) * x + (p.y - a.y) * y) / (x * x + y * y), 0.0f, 1.0f);
    return Away(p, {a.x + x * along, a.y + y * along});
}

constexpr Point kRing{193.3f, 188.1f};
constexpr Point kHole{192.3f, 59.1f};  // what cuts the map round: where it comes to lie within the ring
constexpr float kHoleRadius = 51.4f, kRingRadius = 60.3f;
constexpr Point kNorth{194, 242};  // the mark of the north hangs from it, half a disc
constexpr float kNorthRadius = 12.3f;

void Ring(Sheet& to, Point p) {
    const float away = Away(p, kRing);
    if (away > kRingRadius + 1) return;
    to.Put(to.Cover(51.2f - away), 0, 0, 0.43f);
    const float level = Blend(0.6f, 0.74f, (away - 51.2f) / 3.4f);
    to.Put(to.Between(away, 51.2f, 54.7f), 0, level, level * kTintSolid);
    to.Put(to.Between(away, 54.7f, kRingRadius),
           Blend(0.29f, Rim(p, kRing), (away - 55.6f) / 1.2f) * Blend(1, 0.8f, (away - 59) / 1.3f), 0, 0.565f);
}

void North(Sheet& to, Point p) {
    const float away = Away(p, kNorth);
    if (away > kNorthRadius + 2) return;
    to.Over(to.Cover(p.y - kNorth.y) * std::clamp(kNorthRadius + 1.2f - away, 0.0f, 1.0f), 0, 0, 0.4f);
    to.Put(std::min(to.Cover(kNorthRadius - away), to.Cover(p.y - 241.4f)), 0.67f, 0, 0.58f);
    float level = Blend(1, 0.68f, (p.x - 186 + (p.y - 243) * 0.4f) / 9);
    to.Put(std::min(to.Cover(kNorthRadius - 1.7f - away), to.Cover(p.y - 243)), 0, level, level * kTintSolid);
    constexpr float kLeft = 190, kRight = 199, kLow = 247, kHigh = 250, kHalf = 1.05f;
    const float letter = std::min({ToLine(p, {kLeft, kLow}, {kLeft, kHigh}), ToLine(p, {kRight, kLow}, {kRight, kHigh}),
                                   ToLine(p, {kLeft, kHigh}, {kRight, kLow})});
    to.Put(to.Cover(kHalf - letter), 1, 0, 0.575f);
}

// The bars are parts of large circles; what they show is cut out of them by height
struct Bar {
    float middle, width;
    bool parted;
};
constexpr std::array<Bar, 3> kBars = {{{-200.4f, 3.1f, false}, {-153.9f, 3.5f, false}, {-106.8f, 3.1f, true}}};
constexpr float kBarsMiddle = 98.7f, kBarRadius = 241, kTip = 17.3f, kEnd = 228;
constexpr std::array<float, 4> kGaps = {56, 99, 142, 185};
constexpr float kGap = 3;
constexpr float kBarsRight = 145;

}  // namespace

Picture DrawMap(int finer) {
    Sheet sheet(finer);
    sheet.Each([&](Point p) {
        p.y = kSide - p.y;  // all is measured with the bottom row first
        if (p.x < kSide / 2) return;
        if (p.y < kSide / 2) return sheet.Put(sheet.Cover(kHoleRadius - Away(p, kHole)), 1, 0, 0.98f);
        Ring(sheet, p);
        North(sheet, p);
    });
    return sheet.Take();
}

Picture DrawBars(int finer) {
    Sheet sheet(finer);
    const float tip = std::asin((kTip - kBarsMiddle) / kBarRadius);
    sheet.Each([&](Point p) {
        p.y = kSide - p.y;
        if (p.x > kBarsRight || p.y > kEnd + 1) return;
        for (const Bar& bar : kBars) {
            const float x = p.x - bar.middle, y = p.y - kBarsMiddle;
            float cover = sheet.Cover(bar.width / 2 - std::abs(std::hypot(x, y) - kBarRadius));
            if (cover <= 0) continue;
            cover *= sheet.Cover((std::atan2(y, x) - tip) * kBarRadius) * sheet.Cover(kEnd - p.y);
            if (bar.parted)
                for (float gap : kGaps) cover *= 1 - sheet.Between(p.y, gap, gap + kGap);
            sheet.Over(cover, 1, 0, 1);
        }
    });
    return sheet.Take();
}

Picture DrawDamage(int finer) {
    constexpr DamagePiece kPiece;
    constexpr float kInner = 46.9f, kOuter = 50.2f;  // between the dial's face and its ring, see gauge_art.cpp
    constexpr float kHalf = kDamagePieceAngle / 360 * kPi;
    Sheet sheet(finer, gauge_art::kDamageSide);
    sheet.Each([&](Point p) {
        // half as high as wide on the console
        const float out = (float(gauge_art::kDamageSide) - p.y) / 2 - float(kPiece.middle_x);
        const float along = p.x - float(kPiece.middle_y), away = std::hypot(out, along);
        const float end = (kHalf - std::abs(std::atan2(along, out))) * away;
        sheet.Over(sheet.Between(away, kInner, kOuter) * sheet.Cover(end), 1, 0, 1);
    });
    return sheet.Take();
}

bool HasMap(float u) { return u - std::floor(u) > 0.5f; }
bool HasBars(float u) { return u < kBarsRight / kSide; }

bool IsHole(float v) { return v - std::floor(v) < 0.5f; }

}  // namespace sheet_art
