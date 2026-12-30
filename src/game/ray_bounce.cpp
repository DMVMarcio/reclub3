#include "game/ray_bounce.h"

#include "game/bounce_hlsl.h"
#include "game/materials.h"
#include "game/ray_look_hlsl.h"
#include "game/ray_scene.h"
#include "game/steady_light.h"

namespace {

struct Constants {
    ray_scene::Eye eye;
    float frame, unused[3];
};

const std::string kHlsl = RAY_VIEW_HLSL("float frame; float3 un4;") FACES_HLSL BOUNCE_HLSL R"(
Texture2D<float4> scene : register(t1);
Texture2D<float4> faces : register(t2);
)" STEADY_HLSL RAY_LOOK_HLSL R"(
static const float FAR = 160, REACH = 40;  // metres ahead, and that a ray goes
static const int RAYS = 4;
static const float PI = 3.14159265;
static const float MOST = 3;  // of one ray: a small sign that few rays meet would leave spots

void find(float4 p : SV_Position) {
    float3 sum = 0;
    float4 face = faces.Load(int3(p.xy, 0));
    if (face.z < FAR) {
        float3 at = Place(Whole(p.xy)), normal = Unpacked(face.xy);
        float3 side = normalize(cross(normal, abs(normal.y) < 0.9 ? float3(0, 1, 0) : float3(1, 0, 0)));
        float3 other = cross(normal, side), from = Above(at, normal);
        float turn = Other(Turn(p.xy), frame), begin = Other(Begin(p.xy), frame);
        // as many towards each part of the half sphere as a surface takes light from there
        for (int i = 0; i < RAYS; i++) {
            float angle = (i + turn) / RAYS * 2 * PI, out_ = frac(begin + (i + turn) * 0.618034);
            float3 along = World((side * cos(angle) + other * sin(angle)) * sqrt(out_) + normal * sqrt(1 - out_));
            Hit hit = Follow(from, along, 0, REACH);
            if (hit.away >= 0)
                sum += min(Sent(Look(hit, from, along)), MOST) * saturate(2 - 2 * hit.away / REACH);
        }
    }
    drawn[uint2(p.xy)] = float4(sum / RAYS, 0);
}
)";

}  // namespace

namespace ray_bounce {

bool Find(gpu::RenderContext& context, const gpu::TargetBase& target, gpu::Picture* depth, gpu::Picture* scene,
          gpu::Picture* faces, float frame, gpu::Picture& out) {
    const ray_scene::Eye* eye = ray_scene::View();
    if (!eye) return false;
    Constants c{*eye, frame, {}};
    int32_t rect[4];
    if (!view::Fit(c.eye.view, target, rect)) return false;
    for (int i = 0; i < 4; i++) rect[i] = (rect[i] + i / 2) / 2;
    return ray_scene::Run(context, {.hlsl = &kHlsl,
                                    .ps = "find",
                                    .in = {depth, scene, faces},
                                    .out = &out,
                                    .constants = &c,
                                    .bytes = sizeof(c),
                                    .rect = rect});
}

}  // namespace ray_bounce
