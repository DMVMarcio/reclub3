#pragma once
#include <cstdint>

#include "game/scene.h"
#include "gpu/render_hooks.h"

// The city around the player as cars show it in their paint, on any graphics card: what the picture has shown of its
// walls, signs and streets is kept by its place, and takes the place of the console's one drawing of a street.
namespace city_mirror {

// game thread
bool Wanted();
void Send(const scene::Camera& camera);  // the city and the sky are drawn and lit, and no mist, beam or smoke is

// render thread
void Take(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
// into the picture cars reflect, once the console has made it; false when that is to stay
bool Draw(gpu::RenderContext& context, const gpu::State& state, const scene::Vec3& eye);
// the stage of a car's draw that reads it, -1 for none; tyres have a smaller copy. And what CITY_MIRROR_HLSL has to know
int Stage(const gpu::State& state, bool small);
void Tell(float values[4]);
void Reset();

}  // namespace city_mirror

// For the pixel shaders of car_paint.cpp: MIRROR and MIRROR_SAMPLER are the picture's, and c55 the place it is seen from.
// It is an octahedron's faces laid flat, straight up in the middle; its colours are square roots of a quarter, and its
// alpha how far each is, for a panel to see it from where it stands
#define CITY_MIRROR_HLSL \
    R"(
float4 MirrorAt(float3 way) {
    way /= abs(way.x) + abs(way.y) + abs(way.z);
    float2 at = way.y >= 0 ? way.xz : (1 - abs(way.zx)) * (way.xz >= 0 ? 1 : -1);
    float4 s = MIRROR.SampleLevel(MIRROR_SAMPLER, clamp(at * 0.5 + 0.5, 0.002, 0.998), 0);
    return float4(s.rgb * s.rgb * 4, s.a);
}
float3 City(float3 at, float3 normal) {
    float3 way = reflect(normalize(at - c[1].xyz), normal);
    float share = MirrorAt(way).a;
    way = normalize(at - c[55].xyz + way * (20 * share / max(1 - share, 0.03)));
    // a curved panel squeezes much of it into a pixel
    float3 across = ddx(way), down = ddy(way);
    float3 sum = 0;
    for (int i = 0; i < 4; i++)
        sum += MirrorAt(way + across * ((i & 1) * 0.5 - 0.25) + down * ((i >> 1) * 0.5 - 0.25)).rgb;
    return sum / 4;
}
// what the clear coat shows of it, over the console's own share
float3 Coat(Finish f, float3 at, float3 normal, float3 city) {
    float slant = 1 - saturate(dot(normal, normalize(c[1].xyz - at)));
    return city * (f.mirror + (1 - f.mirror) * (0.06 + slant * slant * slant) * min(f.horizon, 1));
}
)"
