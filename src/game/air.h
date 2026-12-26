#pragma once
#include <vector>

#include "game/light_sources.h"
#include "game/scene.h"
#include "game/view.h"
#include "gpu/render_hooks.h"

// What the passes that draw things in the air share, rain and smoke: the view, the world around it and the lamps that
// light them.
namespace air {

constexpr size_t kLights = 24;

struct Air {
    view::View view;
    float up[3], lights;  // the world's, as the camera sees it, and how many lamps
    float right[3], seconds;
    float over[3], amount;  // of rain, 0 to 1
    float back[3], unused0;
    float place[3], unused1;
    float size[2], unused2[2];  // of the target, in pixels: the renderer's to set
    light_sources::Light light[kLights];
};

Air Of(const scene::Camera& camera, const std::vector<light_sources::Light>& lights);
// ready for the target the game draws to, with what is ahead of each pixel; null when it can't be read
gpu::Picture* Fit(gpu::RenderContext& context, const gpu::State& state, Air& air, gpu::TargetBase*& picture,
                  int32_t rect[4]);

}  // namespace air

// The same in HLSL, after which `more` declares the pass's own constants. Places are as in VIEW_HLSL
#define AIR_HLSL(more)                                                                                      \
    VIEW_HLSL(                                                                                              \
        "float3 up; float lights; float3 right_; float seconds; float3 over; float amount; float3 back; "   \
        "float unused0; float3 place; float unused1; float2 size; float2 unused2; float4 light_[96];" more) \
    LIGHT_HLSL                                                                                              \
    R"(
Light Sent(uint i) {
    i *= 4;
    Light l = {light_[i].xyz, light_[i].w, light_[i + 1].xyz, light_[i + 1].w, light_[i + 2].xyz, light_[i + 2].w,
               light_[i + 3].x, light_[i + 3].y, light_[i + 3].z, light_[i + 3].w};
    return l;
}
float3 World(float3 seen) { return right_ * seen.x + over * seen.y + back * seen.z; }
float3 Seen(float3 world) { return float3(dot(world, right_), dot(world, over), dot(world, back)); }

// what a lamp sends to a place in the air
float InAir(Light l, float3 to, float away) {
    float left = saturate(1 - away / l.reach);
    float amount = left * left / (1 + away * away / (l.core * l.core));
    if (l.cone > -1) amount *= smoothstep(l.cone, lerp(l.cone, 1, 0.75), dot(-to, normalize(l.direction)));
    return amount;
}

// where a pixel of the picture is for the graphics card
float4 Corner(float2 pixel) { return float4(pixel / size * float2(2, -2) + float2(-1, 1), 0, 1); }

float Random(float3 cell) {
    uint3 u = uint3(int3(cell));
    uint n = u.x * 1597334677u ^ u.y * 3812015801u ^ u.z * 2798796415u;
    n = (n ^ (n >> 15)) * 2246822519u;
    return float((n ^ (n >> 13)) & 0xFFFFFF) / 16777215;
}
)"
