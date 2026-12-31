// Cars and people near the camera that are out of the picture, or behind a wall, are drawn all the same when rays or the
// shadows of sun and moon want them: a reflection shows what is behind the camera, and shadows come in from the side. The
// game asks of each, as it draws it, whether the view holds it. Near ones it is told yes, and the card drops what falls
// outside: they reach ray_scene.cpp and sun_casters.cpp as any other thing does, moved, posed and painted by the game.
#include <cstdint>

#include "common/ray_tracing.h"
#include "game/city_parts.h"
#include "game/sun_casters.h"
#include "xdk/hle.h"

using namespace kernel;
using scene::operator-;
using scene::Vec3;

namespace {

constexpr float kForRays = 60, kForShadows = 35;  // metres; a shadow of the hour's low light is about as long
constexpr uint32_t kCameraPlace = 0x559890;       // of the camera drawn with now
constexpr uint32_t kInView = 2;                   // what the tests give for a ball partly in it, 0 for one outside

// a race car's drawing: where it is, and for each view whether the city leaves it in sight
constexpr uint32_t kCarPlace = 0xC4, kCarInSight = 0x40;

bool g_asked = false;  // by the drawing of a car or a person

bool Near(const Vec3& place) {
    const float reach = ray_tracing::Any() ? kForRays : sun_casters::Wanted() ? kForShadows : 0;
    const Vec3 to = place - city_parts::Read(kCameraPlace);
    return scene::Dot(to, to) < reach * reach;
}

// the drawing of one of them, thiscall(phase)
void Drawn(X86Context& ctx, uint8_t* base, void (*draw)(X86Context&, uint8_t*)) {
    g_asked = true;
    draw(ctx, base);
    g_asked = false;
}

// a test of a ball, its middle and radius at the first argument: 0 when the view does not hold it
void Test(X86Context& ctx, uint8_t* base, void (*test)(X86Context&, uint8_t*)) {
    const bool near = g_asked && Near(city_parts::Read(R32(ctx.esp + 4)));
    test(ctx, base);
    if (near && !ctx.eax) ctx.eax = kInView;
}

}  // namespace

// Traffic
X86_EXTERN_FUNC(__imp__sub_00073FF0);
X86_FUNC(sub_00073FF0) { Drawn(ctx, base, __imp__sub_00073FF0); }
// People
X86_EXTERN_FUNC(__imp__sub_00223ED0);
X86_FUNC(sub_00223ED0) { Drawn(ctx, base, __imp__sub_00223ED0); }
// The race's cars, whose parts are tested one by one
X86_EXTERN_FUNC(__imp__sub_000FDC60);
X86_FUNC(sub_000FDC60) { Drawn(ctx, base, __imp__sub_000FDC60); }

// Balls in the view: of the frame's view thiscall(ball, distance), of the camera thiscall(ball), and of the shapes'
// thiscall(ball, distance)
X86_EXTERN_FUNC(__imp__sub_001A2C70);
X86_FUNC(sub_001A2C70) { Test(ctx, base, __imp__sub_001A2C70); }
X86_EXTERN_FUNC(__imp__sub_001A2930);
X86_FUNC(sub_001A2930) { Test(ctx, base, __imp__sub_001A2930); }
X86_EXTERN_FUNC(__imp__sub_000715B0);
X86_FUNC(sub_000715B0) { Test(ctx, base, __imp__sub_000715B0); }

// Whether the city hides a ball: thiscall(middle, radius), al
X86_EXTERN_FUNC(__imp__sub_001A3440);
X86_FUNC(sub_001A3440) {
    const bool near = g_asked && Near(city_parts::Read(R32(ctx.esp + 4)));
    __imp__sub_001A3440(ctx, base);
    if (near) ctx.eax &= ~0xFFu;
}

// Whether the city hides a race car from a view, kept in its drawing: thiscall(view, matrix)
X86_EXTERN_FUNC(__imp__sub_000FB880);
X86_FUNC(sub_000FB880) {
    const uint32_t car = ctx.ecx, view = R32(ctx.esp + 4);
    __imp__sub_000FB880(ctx, base);
    uint32_t& in_sight = G<uint32_t>(car + kCarInSight + view * 4);
    if (!in_sight && Near(city_parts::Read(car + kCarPlace))) in_sight = 1;
}
