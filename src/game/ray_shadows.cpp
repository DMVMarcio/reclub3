#include "game/ray_shadows.h"

#include <algorithm>

#include "game/light_hlsl.h"
#include "game/light_sources.h"
#include "game/ray_scene.h"

namespace {

struct Constants {
    ray_scene::Eye eye;
    float up[3];  // of the world, as the camera sees it
    float lights;
};

const std::string kHlsl = RAY_VIEW_HLSL("float3 up; float lights;") LIGHT_HLSL R"(
Texture2D<float4> surface : register(t1);
StructuredBuffer<Light> sent : register(t3, space1);

static const float OWN = 0.7;  // metres around a light, where its own glass and housing are

void light(float4 p : SV_Position) {
    float4 kept = surface.Load(int3(p.xy, 0));
    float3 sum = 0;
    if (kept.a > 0) {
        float3 at = Place(p.xy), normal = normalize(kept.xyz * 2 - 1);
        float3 from = Above(at, normal);
        for (uint i = 0; i < uint(lights); i++) {
            Light l = sent[i];
            float amount = Amount(l, up, at, kept);
            if (amount * max(l.colour.r, max(l.colour.g, l.colour.b)) < 0.008) continue;
            float3 way = eye_place + World(Shining(l, up, p.xy)) - from;
            float distance = length(way), end = distance - OWN;
            // light that only grazes a surface is stopped by its own flat faces here and there: it goes little by little
            amount *= smoothstep(0, 0.12, dot(World(normal), way) / distance);
            if (amount > 0 && end > 0 && Blocked(from, way / distance, end))
                amount *= Hangs(l, up) && kept.a < 0.75 ? -l.casts : 0;
            sum += l.colour * amount;
        }
    }
    drawn[uint2(p.xy)] = float4(sum, 0);
}
)";

}  // namespace

namespace ray_shadows {

bool Light(gpu::RenderContext& context, const gpu::TargetBase& target, gpu::Picture* depth, gpu::Picture* surface,
           const float up[3], std::span<const float> lights, gpu::Picture& out) {
    const ray_scene::Eye* eye = ray_scene::View();
    if (!eye) return false;
    Constants c{.eye = *eye, .up = {up[0], up[1], up[2]}};
    c.lights = float(lights.size_bytes() / sizeof(light_sources::Light));
    int32_t rect[4];
    if (!view::Fit(c.eye.view, target, rect)) return false;
    return ray_scene::Run(context, {.hlsl = &kHlsl,
                                    .ps = "light",
                                    .in = {depth, surface},
                                    .out = &out,
                                    .constants = &c,
                                    .bytes = sizeof(c),
                                    .rect = rect,
                                    .extra = lights.data(),
                                    .extra_bytes = lights.size_bytes()});
}

}  // namespace ray_shadows
