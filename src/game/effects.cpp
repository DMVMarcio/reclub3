// Leaves out the effects switched off in src/common/effects.h. The race's frame (0x2BE8E0) draws the city in phases
// (0x92960) and then each effect with a call of its own; most need nothing more than to go without that call, and the
// others are told below. All of it follows the settings from one frame to the next.
#include "common/effects.h"

#include <bit>

#include "game/frame_time.h"
#include "game/glow_blur.h"
#include "game/motion_blur.h"
#include "game/picture_look.h"
#include "game/scene_pass.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

// an effect drawn by a thiscall that takes nothing the frame needs back
#define LEAVE_OUT_WHEN_OFF(address, setting, arguments, part)    \
    X86_EXTERN_FUNC(__imp__sub_##address);                       \
    X86_FUNC(sub_##address) {                                    \
        if (!effects::setting) return Return(ctx, 0, arguments); \
        frame_time::During during(ctx, frame_parts::part);       \
        __imp__sub_##address(ctx, base);                         \
    }

constexpr uint32_t kTrafficShadows = 0x4AFD01;  // a byte: the game's own switch, always on
constexpr uint32_t kGlowsOn = 0x128;            // in the list of light glows, a byte
constexpr uint32_t kHeadlightList = 0x4EA730;   // the headlights to draw in this frame

// the parts of the city, drawn in the phases of their bits
constexpr uint32_t kParts = 0x507104, kPartCount = 18;
constexpr uint32_t kPartPhases = 4;
constexpr uint32_t kRoadPhase = 4;  // the picture that the wet road reflects
constexpr uint32_t kBlocks = 0x44E7D0, kFarBlocks = 0x44E770, kProps = 0x4658B8;  // vtables

constexpr uint32_t kSetDrawColor = 0x2D3A60, kNoDrawColor = 0xFFFFFFFF;  // cdecl(color), by the first texture stage
// the second texture stage: its colour and alpha operations as the game last set them, as the console's Direct3D will
// send them, and the bits that make it do so
constexpr uint32_t kSecondStageSet[] = {0x559568, 0x559578}, kSecondStageToSend[] = {0x422990, 0x4229A0};
constexpr uint32_t kStagesChanged = 0x4228D8, kStageOperations = 0x800, kStageOff = 1;
constexpr uint32_t kClear = 0x2D1850;  // cdecl(what, color, depth, stencil)
constexpr uint32_t kClearColor = 0xF0;

bool g_making_paint_map = false;

bool IsCity(uint32_t part) {
    uint32_t vtable = R32(part);
    return vtable == kBlocks || vtable == kFarBlocks || vtable == kProps;
}

}  // namespace

LEAVE_OUT_WHEN_OFF(00032220, g_light_trails, 0, kEffects)
LEAVE_OUT_WHEN_OFF(000992C0, g_sun_glare, 6, kEffects)
LEAVE_OUT_WHEN_OFF(003316F0, g_road_reflections, 0, kRoadPicture)
LEAVE_OUT_WHEN_OFF(00332460, g_car_reflections, 0, kCarPicture)
LEAVE_OUT_WHEN_OFF(00332810, g_car_reflections, 10, kCarPicture)
LEAVE_OUT_WHEN_OFF(00032A40, g_haze, 0, kEffects)
LEAVE_OUT_WHEN_OFF(000337D0, g_particles, 0, kParticles)
LEAVE_OUT_WHEN_OFF(000382A0, g_particles, 0, kParticles)
LEAVE_OUT_WHEN_OFF(00337820, g_rain, 0, kEffects)
LEAVE_OUT_WHEN_OFF(00335430, g_rain, 0, kEffects)

// the blur at the edges of the picture, thiscall(1): with motion_blur.cpp it would be there twice
X86_EXTERN_FUNC(__imp__sub_000463D0);
X86_FUNC(sub_000463D0) {
    if (!effects::g_speed_blur || (motion_blur::Wanted() && scene_pass::Drawing())) return Return(ctx, 0, 1);
    __imp__sub_000463D0(ctx, base);
}

// the glow, thiscall(), the last thing over the scene. It leaves the texture stages plain, and the garage's frame counts
// on it: with the ones of the last car part drawn, it would be painted white
X86_EXTERN_FUNC(__imp__sub_00043520);
X86_FUNC(sub_00043520) {
    if (effects::g_glow && !(picture_look::Glows() && scene_pass::Drawing())) {
        glow_blur::SendBegin(ctx);
        __imp__sub_00043520(ctx, base);
        return glow_blur::SendEnd(ctx);
    }
    CallGuest(ctx, kSetDrawColor, {kNoDrawColor});
    for (int i = 0; i < 2; i++) {
        W32(kSecondStageSet[i], kStageOff);
        W32(kSecondStageToSend[i], kStageOff);
    }
    W32(kStagesChanged, R32(kStagesChanged) | kStageOperations);
    Return(ctx, 0, 0);
}

// the glows of lights, thiscall(): its own switch empties the list without drawing it
X86_EXTERN_FUNC(__imp__sub_00099BB0);
X86_FUNC(sub_00099BB0) {
    uint32_t list = ctx.ecx;
    uint8_t on = G<uint8_t>(list + kGlowsOn);
    if (!effects::g_light_glows) G<uint8_t>(list + kGlowsOn) = 0;
    __imp__sub_00099BB0(ctx, base);
    G<uint8_t>(list + kGlowsOn) = on;
}

// the headlights on the road, thiscall(phase): each frame links them again, so a list left as it is would go in circles
X86_EXTERN_FUNC(__imp__sub_0003D9D0);
X86_FUNC(sub_0003D9D0) {
    if (!effects::g_headlights) W32(kHeadlightList, 0);
    __imp__sub_0003D9D0(ctx, base);
}

// the city, phase by phase, thiscall(): it stays out of a reflection that is off. Cars go on in that phase, as they
// place the neon under them in it
X86_EXTERN_FUNC(__imp__sub_00092960);
X86_FUNC(sub_00092960) {
    G<uint8_t>(kTrafficShadows) = effects::g_shadows;
    uint32_t phases[kPartCount] = {};
    for (uint32_t i = 0; i < kPartCount && !effects::g_road_reflections; i++) {
        uint32_t part = R32(R32(kParts) + i * 4);
        if (!part || !IsCity(part)) continue;
        phases[i] = R32(part + kPartPhases);
        W32(part + kPartPhases, phases[i] & ~kRoadPhase);
    }
    __imp__sub_00092960(ctx, base);
    for (uint32_t i = 0; i < kPartCount; i++) {
        if (phases[i]) W32(R32(R32(kParts) + i * 4) + kPartPhases, phases[i]);
    }
}

// makes the picture that cars reflect, thiscall(): one never made would show as noise, so without reflections it is
// made black
X86_EXTERN_FUNC(__imp__sub_00332EF0);
X86_FUNC(sub_00332EF0) {
    g_making_paint_map = !effects::g_car_reflections;
    __imp__sub_00332EF0(ctx, base);
    g_making_paint_map = false;
}

// a rectangle, cdecl(x0, y0, x1, y1, z, u0, v0, u1, v1, color, 0): the first one of that picture gives the sky, where
// no building was drawn, how much it reflects
X86_EXTERN_FUNC(__imp__sub_000E37D0);
X86_FUNC(sub_000E37D0) {
    if (glow_blur::Takes(ctx)) return Return(ctx, 0, 0);
    if (!g_making_paint_map) return __imp__sub_000E37D0(ctx, base);
    uint32_t alpha = R32(ctx.esp + 0x28) & 0xFF000000;
    CallGuest(ctx, kClear, {kClearColor, alpha, std::bit_cast<uint32_t>(1.0f), 0});
    Return(ctx, 0, 0);
}

// the sky, thiscall of four, here the one that cars reflect
X86_EXTERN_FUNC(__imp__sub_0009E000);
X86_FUNC(sub_0009E000) {
    if (g_making_paint_map) return Return(ctx, 0, 4);
    __imp__sub_0009E000(ctx, base);
}
