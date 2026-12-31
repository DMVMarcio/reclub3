#pragma once
#include <cstddef>
#include <cstdint>

#include "game/scene.h"

// What driving does to a car: its brake discs get hot and it gathers dirt, which rain washes off.
namespace car_wear {

// game thread
bool Wanted();
void Step(const scene::Vec3& viewer);  // a view begins, where the player's car is the nearest

// render thread: what a pixel of a piece has to know, for CAR_WEAR_HLSL
constexpr size_t kRegisters = 5;
void Keep(const float* values, uint32_t count);
void Tell(const scene::Vec3& piece, float (*registers)[4]);

}  // namespace car_wear

// In the constants from c50 on: how wet it is (car_paint.cpp), how dirty, how hot the disc of its wheel and the height of
// its lowest point; its axes with its place taken off, which is where it lies from the middle of the car; how tall it is
// and half as long, and 1 for a piece of a wheel
#define CAR_WEAR_HLSL \
    R"(
// Dust, and what splashed up and dried: most of it low and at the rear, in patches. How much of the car it hides
float Dirty(inout Finish f, float3 at) {
    float much = c[50].y, hides;
    float3 on = float3(dot(c[51], float4(at, 1)), dot(c[52], float4(at, 1)), dot(c[53], float4(at, 1)));
    if (c[54].z > 0) {
        hides = much * 0.6;  // of its brakes, all over a wheel that turns
    } else {
        float high = saturate((on.y - c[50].w) / c[54].x), rear = smoothstep(0.45, 1, on.z / c[54].y);
        float lies = lerp(1.7, 0.10, smoothstep(0.0, 0.55, high)) + 0.7 * rear * (1 - 0.8 * high);
        float2 there = float2(on.z + on.x * 0.8, on.y + on.x * 0.3);
        float by = max(fwidth(there.x), fwidth(there.y));
        float patches = Smooth(there * 3.1 + 7) * 0.5 + Smooth(there * float2(9, 5) + 3) * 0.3 +
                        lerp(0.5, Smooth(there * 47), saturate(1.4 - 60 * by)) * 0.2;
        hides = much * lies * lerp(0.25, 1.7, smoothstep(0.3, 0.7, patches));
    }
    hides = 0.92 * (1 - exp(-1.5 * hides));
    f.mirror *= 1 - 0.92 * hides;
    f.horizon *= 1 - 0.92 * hides;
    f.rough = lerp(f.rough, 0.75, hides);
    f.under = lerp(f.under, 0.7, hides);
    return hides;
}
// what is left of its colour under the dirt, which has the light of the city and that of the paint
float3 Under(float3 own, float hides) {
    float3 dust = float3(0.33, 0.27, 0.20) * lerp(1, 0.45, c[50].x);
    float light = dot(own, 0.6);  // near enough what falls there, whatever the paint takes of it
    return lerp(own, dust * (0.24 + c[0].yzw * 0.7 + light), hides);
}
// a disc glows where the pads hold it, from dark red to orange
float3 Hot(float3 at) {
    float heat = c[50].z, far = length(at - float3(c[134].w, c[135].w, c[136].w));
    float shows = saturate((heat - 0.18) / 0.82);
    return float3(1, 0.07 + 0.30 * shows * shows, 0.02 + 0.05 * shows * shows) * (1.15 * shows * smoothstep(0.045, 0.10, far));
}
)"
