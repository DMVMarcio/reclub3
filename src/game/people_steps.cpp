// People walk by their animation: each update the game shows its next frame, and moves a person by as much as the
// animation did since the last one. It counts on 30 updates a second, so people ran at higher rates: at twice their speed
// at 60 fps. Here the animation goes on by the time that passed, and the way is taken between its frames.
#include <algorithm>

#include "common/frame_rate.h"
#include "game/menus.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

// what plays a person's animation
constexpr uint32_t kPlayed = 0x4, kNext = 0x8;   // the animation, and the one to follow it or 0
constexpr uint32_t kFrame = 0xC, kSpeed = 0x10;  // the frame it is at, and how many an update goes on
// of an animation
constexpr uint32_t kClip = 0x4, kMoves = 0xC, kRepeats = 0xD;
constexpr uint32_t kData = 0x8, kPacking = 0x1C;  // of its clip, which begins with how many frames there are
constexpr uint32_t kFrameSize = 8;
constexpr uint32_t kPlaceAt = 0x373E70;  // of a frame's data: thiscall(float out[3], bone, packing, bones there)

struct Place {
    float v[3];
    Place operator+(const Place& o) const { return {v[0] + o.v[0], v[1] + o.v[1], v[2] + o.v[2]}; }
    Place operator-(const Place& o) const { return {v[0] - o.v[0], v[1] - o.v[1], v[2] - o.v[2]}; }
    Place operator*(float k) const { return {v[0] * k, v[1] * k, v[2] * k}; }
};

// where the animation has the person at a frame or between two. `scratch` is room in the game's memory
Place PlaceAt(X86Context& ctx, uint32_t clip, float frame, uint32_t scratch) {
    auto at = [&](uint32_t whole) {
        uint32_t data = R32(clip + kData) + whole * kFrameSize;
        menus::ThisCall(ctx, kPlaceAt, data, {scratch, 0, R32(clip + kPacking), clip + kPacking + 4});
        return Place{GF(scratch), GF(scratch + 4), GF(scratch + 8)};
    };
    uint32_t whole = uint32_t(frame), last = G<uint16_t>(clip) - 1u;
    Place here = at(std::min(whole, last));
    return whole < last ? here + (at(whole + 1) - here) * (frame - float(whole)) : here;
}

}  // namespace

// Goes on by an update: thiscall(out), which gets the frame, whether the next animation begins (a byte), and the way
X86_EXTERN_FUNC(__imp__sub_0022B150);
X86_FUNC(sub_0022B150) {
    constexpr uint32_t kBegins = 0x4, kWay = 0x8;  // of `out`
    const uint32_t player = ctx.ecx, out = R32(ctx.esp + 4);
    if (frame_rate::g_console) return __imp__sub_0022B150(ctx, base);

    const uint32_t played = R32(player + kPlayed), clip = R32(played + kClip);
    const float before = GF(player + kFrame), speed = GF(player + kSpeed),
                now = before + speed * frame_rate::ConsoleFrames();
    const float last = float(G<uint16_t>(clip) - 1);
    Place way;
    if (G<uint8_t>(played + kRepeats) && !R32(player + kNext) && last > 0 && now >= last) {
        // the last frame is the first one again
        float over = std::min(now - last, last);
        way = PlaceAt(ctx, clip, last, out + kWay) - PlaceAt(ctx, clip, before, out + kWay) +
              PlaceAt(ctx, clip, over, out + kWay) - PlaceAt(ctx, clip, 0, out + kWay);
        G<float>(player + kFrame) = G<float>(out) = over;
        G<uint8_t>(out + kBegins) = 0;
        Return(ctx, 0, 1);
    } else {
        G<float>(player + kSpeed) = now - before;
        __imp__sub_0022B150(ctx, base);
        G<float>(player + kSpeed) = speed;
        if (G<uint8_t>(out + kBegins) || GF(out) != now) return;  // it is over
        way = PlaceAt(ctx, clip, now, out + kWay) - PlaceAt(ctx, clip, before, out + kWay);
    }
    if (!G<uint8_t>(played + kMoves)) way = {};
    for (uint32_t i = 0; i < 3; i++) G<float>(out + kWay + i * 4) = way.v[i];
}
