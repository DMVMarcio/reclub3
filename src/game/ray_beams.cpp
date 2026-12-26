#include "game/ray_beams.h"

#include "game/beam_hlsl.h"
#include "game/light_hlsl.h"
#include "game/ray_scene.h"

namespace {

struct Constants {
    ray_scene::Eye eye;
    float up[3];  // of the world, as the camera sees it
    float thick;
    float lights, unused[3];
};

const std::string kHlsl = RAY_VIEW_HLSL("float3 up; float thick; float lights; float3 unused;") LIGHT_HLSL BEAM_HLSL R"(
StructuredBuffer<Light> sent : register(t3, space1);

static const float OWN = 0.7;  // metres around a light, where its own glass and housing are

void beams(float4 p : SV_Position) {
    float3 sum = 0, place = Place(Whole(p.xy));
    for (uint i = 0; i < uint(lights); i++) {
        Light l = sent[i];
        float3 lit;
        float amount = Beam(l, place, p.xy, lit);
        if (amount * max(l.colour.r, max(l.colour.g, l.colour.b)) < 0.002) continue;
        if (l.casts > 0) {
            float3 way = World(l.lamp - lit);
            float distance = length(way);
            if (distance > OWN && Blocked(eye_place + World(lit), way / distance, distance - OWN)) amount *= 1 - l.casts;
        }
        sum += l.colour * amount;
    }
    drawn[uint2(p.xy)] = float4(sum, 0);
}
)";

}  // namespace

namespace ray_beams {

bool Draw(gpu::RenderContext& context, const gpu::TargetBase& target, gpu::Picture* depth, const float up[3],
          float thick, std::span<const float> lights, gpu::Picture& out) {
    const ray_scene::Eye* eye = ray_scene::View();
    if (!eye) return false;
    Constants c{.eye = *eye, .up = {up[0], up[1], up[2]}, .thick = thick};
    c.lights = float(lights.size_bytes() / sizeof(light_sources::Light));
    int32_t rect[4];
    if (!view::Fit(c.eye.view, target, rect)) return false;
    for (int i = 0; i < 4; i++) rect[i] = (rect[i] + i / 2) / 2;
    return ray_scene::Run(context, {.hlsl = &kHlsl,
                                    .ps = "beams",
                                    .in = {depth},
                                    .out = &out,
                                    .constants = &c,
                                    .bytes = sizeof(c),
                                    .rect = rect,
                                    .extra = lights.data(),
                                    .extra_bytes = lights.size_bytes()});
}

}  // namespace ray_beams
