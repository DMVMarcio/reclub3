#include "game/ray_reflections.h"

#include "common/ray_tracing.h"
#include "game/materials.h"
#include "game/ray_scene.h"

namespace {

const std::string kHlsl = RAY_VIEW_HLSL("") FACES_HLSL R"(
Texture2D<float4> scene : register(t1);
Texture2D<float4> road : register(t2);  // how wet, and metres ahead

Texture2D<float4> faces : register(t3);  // of materials.cpp

static const float FAR = 180, REACH = 200;           // metres ahead, and that a ray goes
static const float STRETCH = 0.022, SPREAD = 0.004;  // how rough the water is, along the view and across it
static const float BENDS = 0.12;                      // how much of the relief a reflection follows
static const float COVERS = 0.3;                      // how much a reflection takes the place of the console's
static const float CARS = 80, CARS_FADE = 50;        // metres ahead, where cars no longer reflect

// what a ray sees: the picture itself where it shows the place, or else the shape's own paint
float3 Look(Hit hit, float3 from, float3 along) {
    Record r = records[hit.record];
    float3 paint = Paint(r, hit.triangle_, hit.across, clamp(log2(hit.away / 12), 0, 4)).rgb;
    float3 there = Seen(from + along * hit.away - eye_place);
    if (there.z > -0.5) return paint;
    float2 at = Pixel(there);
    float2 margin = min(at - first, last - at) / (0.04 * (last - first));
    float shown = saturate(min(margin.x, margin.y));
    if (shown <= 0 || abs(Ahead(at) + there.z) > 0.15 + 0.01 * -there.z) return paint;
    return lerp(paint, scene.Load(int3(at, 0)).rgb, shown);
}

void find(float4 p : SV_Position) {
    float4 found = 0;
    float2 kept = road.Load(int3(p.xy, 0)).rg;
    float4 face = faces.Load(int3(p.xy, 0));
    float away = Ahead(p.xy);
    if ((kept.r > 0 || face.w > 0) && away < FAR && abs(kept.g - away) < 0.02 + 0.01 * away) {
        float3 at = Place(p.xy), eye = normalize(at), normal = Normal(p.xy, at), up = Seen(float3(0, 1, 0));
        if (dot(normal, up) > 0.7) {
            // sixteen rays in each 4 x 4 pixels, which are averaged later: water draws lights out towards the viewer
            float3 side = normalize(cross(eye, normal)), along = cross(normal, side);
            float3 leans = face.z > 0 ? (Unpacked(face.xy) - normal) * BENDS : 0;
            float rough = 1 - 0.9 * face.w;  // still water is a mirror
            float3 bent = normalize(normal + leans + along * (Turn(p.xy) * 2 - 0.94) * STRETCH * rough +
                                    side * (Begin(p.xy) * 2 - 1) * SPREAD * rough);
            float3 ray = reflect(eye, bent);
            if (dot(ray, up) > 0) {
                float3 from = Above(at, normal), way = World(ray);
                Hit hit = Follow(from, way, 0, REACH);
                if (hit.away >= 0) found = float4(Look(hit, from, way), 1) * saturate(2 - 2 * hit.away / REACH);
            }
        }
    }
    drawn[uint2(p.xy)] = found;
}

void cars(float4 p : SV_Position) {
    float4 found = 0;
    float away = Ahead(p.xy);
    if (away < CARS) {
        // the shape under the pixel tells whether it is paint, and which way it faces with the curve it is drawn with
        float3 way = Place(p.xy), eye = normalize(World(way));
        float distance = length(way), slack = 0.05 + 0.01 * distance;
        Hit mine = Follow(eye_place, eye, max(distance - slack, 0), distance + slack);
        if (mine.away >= 0 && (records[mine.record].flags & REFLECTS)) {
            float3 from = eye_place + eye * mine.away + mine.normal * 0.02, ray = reflect(eye, mine.normal);
            Hit hit = Follow(from, ray, 0, REACH);
            float slant = 1 - saturate(dot(-eye, mine.normal));
            float share = 0.14 + 0.45 * slant * slant * slant;
            share *= saturate((CARS - away) / (CARS - CARS_FADE));
            if (hit.away >= 0) found = float4(Look(hit, from, ray), COVERS) * share * saturate(2 - 2 * hit.away / REACH);
        }
    }
    drawn[uint2(p.xy)] = found;
}
)";

const char* const kCopy = R"(
Texture2D<float4> found : register(t0);
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}
float4 copy(float4 p : SV_Position) : SV_Target { return found.Load(int3(p.xy, 0)); }
)";

gpu::Picture* g_road = nullptr;
gpu::Picture* g_cars = nullptr;
gpu::Picture* g_none = nullptr;  // a black pixel: reads beyond it are 0

bool Trace(gpu::RenderContext& context, const char* ps, const gpu::TargetBase& target,
           std::initializer_list<gpu::Picture*> in, gpu::Picture*& out, int32_t rect[4]) {
    const ray_scene::Eye* eye = ray_scene::View();
    if (!eye || !view::Ensure(context, out, target.w, target.h, DXGI_FORMAT_R16G16B16A16_FLOAT)) return false;
    ray_scene::Eye c = *eye;
    if (!view::Fit(c.view, target, rect)) return false;
    ray_scene::Pass pass{
        .hlsl = &kHlsl, .ps = ps, .in = {}, .out = out, .constants = &c, .bytes = sizeof(c), .rect = rect};
    std::copy(in.begin(), in.end(), pass.in);
    return ray_scene::Run(context, pass);
}

}  // namespace

namespace ray_reflections {

gpu::Picture* FindRoad(gpu::RenderContext& context, const gpu::TargetBase& target, gpu::Picture* depth,
                       gpu::Picture* scene, gpu::Picture* road, gpu::Picture* faces) {
    int32_t rect[4];
    if (!faces && !(faces = view::Ensure(context, g_none, 1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT))) return nullptr;
    return Trace(context, "find", target, {depth, scene, road, faces}, g_road, rect) ? g_road : nullptr;
}

void DrawCars(gpu::RenderContext& context, const gpu::State& state) {
    if (!ray_tracing::CarReflections()) return;
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (!picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    gpu::Picture* ahead = context.ReadTarget(*depth);
    gpu::Picture* seen = context.CopyTarget(*picture);
    gpu::PassInfo pass{.hlsl = kCopy, .ps = "copy", .blend = gpu::PassBlend::Over};
    if (!ahead || !seen || !Trace(context, "cars", *picture, {ahead, seen}, g_cars, pass.rect)) return;
    pass.in[0] = g_cars;
    context.RunPass(pass, *picture);
}

void Reset() { g_road = g_cars = g_none = nullptr; }

}  // namespace ray_reflections
