// Keeps the glow of cars' lamps on the lamps. A glow is a round halo, sized in metres, and a star of three streaks sized
// on the screen: on the console, with 480 lines, that kept a lamp far away from vanishing. The farther the car, the
// bigger its star: 0.7 m wide at 60 m, wider than the car at 230 m, a blur where the lamps should be. Here the star keeps
// the size it has a few metres away, down to a smaller one on the screen.
#include <algorithm>

#include "common/effects.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

// in a glow
constexpr uint32_t kSize = 0x70, kDistance = 0xA0, kMetres = 0xA6, kWidth = 0xA8;
// the same in the list of what will be drawn, from the entry's base
constexpr uint32_t kListed = 0x2C4, kListedSize = kListed + kSize, kListedWidth = kListed + kWidth;
constexpr uint32_t kSlope = 0x2A8;  // in the list: how much of the view a metre away is to its edge

// who offers the lamps of cars, traffic's and the race's, by where the call that adds a glow returns
constexpr uint32_t kCarsFrom = 0x96770, kCarsTo = 0x98000;

constexpr float kNear = 8;                                    // m, where the console's size looks right
constexpr float kLeastLength = 0.018f, kLeastWidth = 0.005f;  // parts of half the screen

bool Ours(uint32_t from) { return effects::g_sharp_car_lamps && from >= kCarsFrom && from < kCarsTo; }

struct Star {
    float length, width;
};

// what the console makes of a glow at a distance, as in 0x95BEB
Star Console(uint32_t glow, float distance, float slope) {
    float far = std::clamp(distance * 0.01f, 0.0f, 1.0f), reach = distance * slope;
    return {(1 - 0.75f * far) * GF(glow + kSize) * 0.25f * reach, (0.05f - 0.034f * far) * reach + GF(glow + kWidth)};
}

Star Kept(uint32_t glow, float slope) {
    float distance = GF(glow + kDistance), reach = distance * slope;
    Star now = Console(glow, distance, slope), near = Console(glow, std::min(distance, kNear), slope);
    return {std::min(now.length, std::max(near.length, kLeastLength * reach)),
            std::min(now.width, std::max(near.width, kLeastWidth * reach))};
}

}  // namespace

// Hook where a glow's star has its size: the glow at esi, the list at edi, its entry at ebp
void CarLampStar(X86Context& ctx, uint8_t*) {
    if (!Ours(R32(ctx.esp + 0x20)) || G<uint8_t>(ctx.esi + kMetres)) return;
    Star star = Kept(ctx.esi, GF(ctx.edi + kSlope));
    G<float>(ctx.ebp + kListedSize) = star.length;
    G<float>(ctx.ebp + kListedWidth) = star.width;
}

// Hook where the point that takes the glow's place far away has its size, in st(0)
void CarLampPoint(X86Context& ctx, uint8_t*) {
    if (!Ours(R32(ctx.esp + 0x30))) return;
    float slope = GF(ctx.edi + kSlope), distance = GF(ctx.esi + kDistance);
    X87_ST(0) *= Kept(ctx.esi, slope).width / Console(ctx.esi, distance, slope).width;
}
