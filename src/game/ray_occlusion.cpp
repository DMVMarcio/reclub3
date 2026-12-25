#include "game/ray_occlusion.h"

#include "game/ray_scene.h"

namespace {

const std::string kHlsl = RAY_VIEW_HLSL("") R"(
static const float RADIUS = 4;  // metres
static const float FAR = 160;   // where ambient_occlusion lets it go
static const int RAYS = 6;
static const float PI = 3.14159265;

void find(float4 p : SV_Position) {
    float3 at = Place(p.xy);
    float open = 1;
    if (-at.z < FAR) {
        float3 normal = Normal(p.xy, at);
        float3 side = normalize(cross(normal, abs(normal.y) < 0.9 ? float3(0, 1, 0) : float3(1, 0, 0)));
        float3 other = cross(normal, side), from = Above(at, normal);
        float turn = Turn(p.xy), begin = Begin(p.xy);
        open = 0;
        // evenly over the half sphere, more of them straight up, where a surface takes most light from
        for (int i = 0; i < RAYS; i++) {
            float angle = (i + turn) / RAYS * 2 * PI, out_ = frac(begin + i * 0.618034);
            float wide_ = sqrt(out_);
            float3 along = (side * cos(angle) + other * sin(angle)) * wide_ + normal * sqrt(1 - out_);
            Hit hit = Follow(from, World(along), 0, RADIUS);
            float near_ = 1 - hit.away / RADIUS;
            open += hit.away < 0 ? 1 : 1 - near_ * near_;
        }
        open /= RAYS;
        // a corner hides half of the sky at most, and light that comes from all of it fades too gently for corners as
        // dark as the city's are at night
        open *= open;
    }
    drawn[uint2(p.xy)] = open;
}
)";

gpu::Picture* g_open = nullptr;

}  // namespace

namespace ray_occlusion {

gpu::Picture* Find(gpu::RenderContext& context, const gpu::TargetBase& target, gpu::Picture* depth) {
    const ray_scene::Eye* eye = ray_scene::View();
    if (!eye || !view::Ensure(context, g_open, target.w, target.h, DXGI_FORMAT_R16G16B16A16_FLOAT)) return nullptr;
    ray_scene::Eye c = *eye;
    int32_t rect[4];
    if (!view::Fit(c.view, target, rect)) return nullptr;
    bool ok = ray_scene::Run(context, {.hlsl = &kHlsl,
                                       .ps = "find",
                                       .in = {depth},
                                       .out = g_open,
                                       .constants = &c,
                                       .bytes = sizeof(c),
                                       .rect = rect});
    return ok ? g_open : nullptr;
}

void Reset() { g_open = nullptr; }

}  // namespace ray_occlusion
