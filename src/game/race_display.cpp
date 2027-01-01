// The race's display is laid out once, when a race loads, for the picture's size, and is stretched with the picture when
// the window has another shape. Its parts hang from anchors at the sides and in the middle. So each is drawn as the game
// draws it, and what comes out is shrunk or grown towards the side its anchor is at: it keeps its shape and its distance
// from there at any size of the window, with nothing of the game's layout changed.
#include "game/race_display.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

#include "common/hud.h"
#include "common/free_camera.h"
#include "game/fill_window.h"
#include "game/gauges.h"
#include "game/scene.h"
#include "xdk/d3d8.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr uint32_t kWidth = 0x4B4D60, kHeight = 0x4B4D64;  // of the picture
constexpr uint32_t kAnchorPlace = 0xB7080;                 // thiscall(which, int* x, int* y) on the anchors
constexpr uint32_t kRace =
    0x53F2E0;  // pointer: how many play on this screen, and of each which quarter or half is theirs
constexpr uint32_t kPlayers = 0x50, kPlayerPlace = 0x128, kPlayerBytes = 0x2C;
constexpr uint32_t kPlayer = 0x88;         // of a display, the number of its player; its anchors begin there, too
constexpr uint32_t kMakeSpace = 0x416850;  // D3DDevice_MakeSpace, stdcall()
constexpr uint32_t kAnchors = 0x18, kAnchor = 0x1C;     // of a part: the anchors, none for some, and which is its own
constexpr uint32_t kGaugesAnchor = 0, kRaceAnchor = 4;  // the numbers of two: speed and revs, time and position
constexpr uint32_t kArrowAside = 0x18;                  // of the arrow: how far from the middle, float
constexpr uint32_t kNotice = 0x451DE0;                  // the blue notice's vtable: hud_notice.cpp places it
constexpr uint32_t kConsoleHeight = 480;                // of the picture, whatever its width
// of a view, up to where and from where on an anchor is one of its sides'. The gauges' is at two thirds of its height
constexpr float kLowSide = 0.35f, kHighSide = 0.6f;
constexpr float kRound = 1;      // the pixel its round parts are round with
constexpr int32_t kBorder = 20;  // the anchors keep this part of the picture free at each side

// from the picture's pixels to where they go: a pixel at p goes to p * scale + move
struct Placing {
    float scale[2] = {1, 1};
    float move[2] = {0, 0};
    bool on = false;  // it is of the display
    bool operator==(const Placing&) const = default;
};
uint32_t g_display = 0;  // the one being drawn
Placing g_sent;          // the game's thread
Placing g_drawn;         // render thread

void Send(X86Context& ctx, const Placing& placing) {
    if (placing == g_sent) return;
    // the texts written so far are still to be read, and belong to the part before
    CallGuest(ctx, kMakeSpace, {});
    g_sent = placing;
    std::array<float, 5> values = {placing.scale[0], placing.scale[1], placing.move[0], placing.move[1],
                                   float(placing.on)};
    d3d::Post(scene::kDisplayPart, values.data(), uint32_t(values.size()));
}

// pixel: the one the part was made for
std::array<float, 2> Scale(float pixel) {
    float size = float(hud::g_size) / 100;
    return {hud::g_keep_shape ? size * pixel / fill_window::Pixel() : size, size};
}

bool Changed() {
    return hud::g_keep_shape || hud::g_sharp || hud::g_size != 100 || hud::g_margin != 100 || !hud::g_gauges ||
           !hud::g_race_info;
}

// a player's part of the picture, from its left or top to its right or bottom, and which of these are the picture's own
struct Reach {
    float low, high;
    bool low_edge, high_edge;
};

// as 0xB7080 works them out for the anchors
std::array<Reach, 2> ViewOf(uint32_t display) {
    uint32_t race = R32(kRace), players = R32(race + kPlayers);
    uint32_t place = R32(race + R32(display + kPlayer) * kPlayerBytes + kPlayerPlace);
    bool left = place == 0 || place == 2 || (place == 1 && players == 2);
    bool right = place == 1 || place == 3 || (place == 0 && players <= 2);
    bool top = place == 0 || (place == 1 && players > 2);
    bool bottom = place >= 2 || (place == 0 && players == 1) || (place == 1 && players == 2);
    auto w = float(R32(kWidth)), h = float(R32(kHeight));
    return {{{left ? 0 : w / 2, right ? w : w / 2, left, right}, {top ? 0 : h / 2, bottom ? h : h / 2, top, bottom}}};
}

// a part held at the nearest of a view's two sides and its middle; border: whether the free space there counts
Placing At(const std::array<Reach, 2>& view, float x, float y, bool border, float pixel = kRound) {
    std::array<float, 2> at = {x, y}, size = {float(R32(kWidth)), float(R32(kHeight))}, scale = Scale(pixel);
    Placing out{.on = true};
    for (size_t i = 0; i < 2; i++) {
        const Reach& reach = view[i];
        float part = (at[i] - reach.low) / (reach.high - reach.low);
        bool low = part<kLowSide, high = part> kHighSide;
        float hold = low ? reach.low : high ? reach.high : (reach.low + reach.high) / 2;
        float free = border ? size[i] / kBorder * (float(hud::g_margin) / 100 - 1) : 0;
        float inwards = low && reach.low_edge ? 1.0f : high && reach.high_edge ? -1.0f : 0.0f;
        out.scale[i] = scale[i];
        out.move[i] = hold * (1 - scale[i]) + inwards * free * scale[i];
    }
    return out;
}

// out of the picture
Placing Away() { return {.move = {-2 * float(R32(kWidth)), 0}, .on = true}; }

Placing Middle(const std::array<Reach, 2>& view) {
    return At(view, (view[0].low + view[0].high) / 2, (view[1].low + view[1].high) / 2, false);
}

// Another pixel for the game while it draws some of the display, so that what is solid in it, as the arrow and the
// mirror, has the shape of the rest
struct PixelOf {
    explicit PixelOf(float pixel) : before(fill_window::Pixel()) {
        if (hud::g_keep_shape) fill_window::SetPixel(pixel);
    }
    ~PixelOf() {
        if (hud::g_keep_shape) fill_window::SetPixel(before);
    }
    float before;
};

}  // namespace

// Hook before each part of the display is drawn, the part in ecx
void DisplayPart(X86Context& ctx, uint8_t*) {
    const bool hide_all = free_camera::g_hide_hud.load(std::memory_order_relaxed);
    if (!Changed() && !hide_all) return;
    uint32_t part = ctx.ecx, eax = ctx.eax, edx = ctx.edx;
    uint32_t anchors = R32(part + kAnchors);
    uint32_t anchor = R32(part + kAnchor);
    if (hide_all ||
        (anchors && ((anchor == kGaugesAnchor && !hud::g_gauges) || (anchor == kRaceAnchor && !hud::g_race_info)))) {
        Send(ctx, Away());
    } else if (!anchors) {
        Send(ctx, {.on = true});
    } else {
        static const uint32_t place = mem::AllocSystem(8);
        ctx.ecx = anchors;
        CallGuest(ctx, kAnchorPlace, {anchor, place, place + 4});
        ctx.ecx = part;
        bool border = R32(part) != kNotice || !hud::g_notice_at_edge;
        Send(ctx, At(ViewOf(anchors), float(int32_t(R32(place))), float(int32_t(R32(place + 4))), border));
    }
    ctx.ecx = part, ctx.eax = eax, ctx.edx = edx;
}

// The whole display: thiscall()
X86_EXTERN_FUNC(__imp__sub_000B6D00);
X86_FUNC(sub_000B6D00) {
    PixelOf pixel(kRound);
    g_display = ctx.ecx;
    __imp__sub_000B6D00(ctx, base);
    Send(ctx, {});
}

// The arrow to the next checkpoint: thiscall(). It is a model before a camera, moved to the side by an amount of its own
// for a wide screen, so it is drawn for the shape the game started with
X86_EXTERN_FUNC(__imp__sub_000D14D0);
X86_FUNC(sub_000D14D0) {
    uint32_t arrow = ctx.ecx;
    bool middle = std::abs(G<float>(arrow + kArrowAside)) < 0.01f;
    if (Changed()) {
        auto view = ViewOf(g_display);
        float x = middle ? (view[0].low + view[0].high) / 2 : view[0].low;
        float y = middle ? view[1].low : (view[1].low + view[1].high) / 2;
        Send(ctx, At(view, x, y, true, fill_window::OwnPixel()));
    }
    ctx.ecx = arrow;
    {
        PixelOf pixel(fill_window::OwnPixel());
        __imp__sub_000D14D0(ctx, base);
    }
    if (hud::g_keep_shape) fill_window::SetPixel(kRound);
    Send(ctx, {});
}

// Its messages, in the middle: thiscall(bool)
X86_EXTERN_FUNC(__imp__sub_000B4720);
X86_FUNC(sub_000B4720) {
    uint32_t ecx = ctx.ecx;
    if (Changed()) Send(ctx, Middle(ViewOf(g_display)));
    ctx.ecx = ecx;
    __imp__sub_000B4720(ctx, base);
    Send(ctx, {});
}

namespace race_display {

void Place(const float* values, uint32_t count) {
    if (count == 5) g_drawn = {{values[0], values[1]}, {values[2], values[3]}, values[4] != 0};
}

bool Drawing() { return g_drawn.on; }

void Viewport(const gpu::TargetBase& target, float view[4], RECT& scissor) {
    if (target.gh != kConsoleHeight) return;
    gauges::SetHeight(target.h);
    if (!Drawing()) return;
    float pixel = float(target.h) / float(target.gh);
    for (size_t i = 0; i < 2; i++) {
        view[i] = view[i] * g_drawn.scale[i] + g_drawn.move[i] * pixel;
        view[i + 2] *= g_drawn.scale[i];
    }
    auto move = [&](LONG at, size_t i, uint32_t size) {
        return std::clamp(LONG(std::lround(float(at) * g_drawn.scale[i] + g_drawn.move[i] * pixel)), 0L, LONG(size));
    };
    scissor = {move(scissor.left, 0, target.w), move(scissor.top, 1, target.h), move(scissor.right, 0, target.w),
               move(scissor.bottom, 1, target.h)};
}

const uint8_t* Clear(const gpu::State& state, uint32_t flags, uint32_t& count, const uint8_t* rects) {
    // The small map empties the picture's alpha where it comes to lie, draws what cuts it round into that and goes by
    // it. A clear knows whole pixels only: one of the map's left out at its edges showed as a dark line beside it
    constexpr uint32_t kAlphaAlone = 0x80;  // D3DCLEAR_TARGET_A
    const int32_t more = flags == kAlphaAlone && rects ? 1 : 0;
    if (!g_sent.on && !more) return rects;
    const Placing placing = g_sent.on ? g_sent : Placing{};
    static std::vector<std::array<int32_t, 4>> moved;
    moved.resize(rects ? count : 1);
    const gpu::Viewport& v = state.viewport;
    if (rects)
        std::memcpy(moved.data(), rects, moved.size() * sizeof(moved[0]));
    else
        moved[0] = {int32_t(v.x), int32_t(v.y), int32_t(v.x + v.w), int32_t(v.y + v.h)};
    for (auto& r : moved)
        for (size_t i = 0; i < 4; i++) {
            const long at = std::lround(float(r[i]) * placing.scale[i % 2] + placing.move[i % 2]);
            r[i] = std::max(0, int32_t(at) + (i < 2 ? -more : more));
        }
    count = uint32_t(moved.size());
    return reinterpret_cast<const uint8_t*>(moved.data());
}

}  // namespace race_display
