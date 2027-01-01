#include "game/ray_reflections.h"

#include "common/ray_tracing.h"
#include "game/materials.h"
#include "game/ray_look_hlsl.h"
#include "game/ray_scene.h"
#include "game/waves_hlsl.h"

namespace {

struct Constants {
    ray_scene::Eye eye;
    float sky[3], unused;  // its colour over the roofs
};

const std::string kHlsl = RAY_VIEW_HLSL("float3 sky; float un4;") FACES_HLSL SKY_OVER_HLSL R"(
Texture2D<float4> scene : register(t1);
Texture2D<float4> road : register(t2);  // how wet, and metres ahead
// open water is kept as 2, unless something was drawn over it since
bool IsWater(float2 at) {
    float2 kept = road.Load(int3(at, 0)).rg;
    return kept.r > 1.5 && abs(kept.g - Ahead(at)) < 0.02 + 0.01 * kept.g;
}
)" OPEN_WATER_HLSL R"(

Texture2D<float4> faces : register(t3);  // of materials.cpp

static const float FAR = 180, REACH = 200;           // metres ahead, and that a ray goes
static const float STRETCH = 0.009, SPREAD = 0.002;  // how rough the water is, along the view and across it
static const float BENDS = 0.12;                      // how much of the relief a reflection follows
static const float WATER_BENDS = 0.5;                 // and of the waves of open water
static const float COVERS = 0.3;                      // how much a reflection takes the place of the console's
static const float CARS = 80, CARS_FADE = 50;        // metres ahead, where cars no longer reflect
)" RAY_LOOK_HLSL R"(
void find(float4 p : SV_Position) {
    float4 found = 0;
    float2 kept = road.Load(int3(p.xy, 0)).rg;
    float4 face = faces.Load(int3(p.xy, 0));
    float away = Ahead(p.xy);
    if ((kept.r > 0 || face.w > 0) && (away < FAR || kept.r > 1.5) && abs(kept.g - away) < 0.02 + 0.01 * away) {
        float3 at = Place(p.xy), eye = normalize(at), normal = Normal(p.xy, at), up = Seen(float3(0, 1, 0));
        bool open = face.w > 1.5;  // water.cpp's, level even where the game has the sea rise
        if (open) normal = up;
        if (dot(normal, up) > 0.7) {
            // sixteen rays in each 4 x 4 pixels, which are averaged later: water draws lights out towards the viewer
            float3 side = normalize(cross(eye, normal)), along = cross(normal, side);
            float3 leans = face.z > 0 ? (Unpacked(face.xy) - normal) * (open ? WATER_BENDS : BENDS) : 0;
            face.w = min(face.w, 1);
            float rough = 1 - 0.9 * face.w;  // still water is a mirror
            float3 bent = normalize(normal + leans + along * (Turn(p.xy) * 2 - 0.94) * STRETCH * rough +
                                    side * (Begin(p.xy) * 2 - 1) * SPREAD * rough);
            float3 ray = reflect(eye, bent);
            if (open) ray = normalize(ray + up * max(0.03 - dot(ray, up), 0));
            if (dot(ray, up) > 0) {
                float3 from = Above(at, normal), way = World(ray);
                float metres = -1;
                float3 far_look = 0;
                // over open water the picture comes first, for the shape of the city ends near and a bay does not. Rays
                // tell what is out of the picture
                [branch] if (open) far_look = FarLook(p.xy, at, ray, up, sky, metres);
                Hit hit = (Hit)0;
                hit.away = -1;
                [branch] if (metres < 0 && away < FAR) hit = Follow(from, way, 0, REACH);
                if (open && hit.away < 0) {
                    found = float4(far_look, Packed(1, abs(metres)));
                } else if (hit.away >= 0) {
                    float share = saturate(2 - 2 * hit.away / REACH);
                    found = float4(Look(hit, from, way) * share, Packed(share, hit.away));
                    // what goes as the ray gets long gives way to the sky
                    if (open) found = float4(found.rgb + far_look * (1 - share), Packed(1, hit.away));
                } else if (face.w > 0) {
                    found = float4(SkyOver(sky, way.y) * face.w, Packed(face.w, REACH));
                }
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
           std::initializer_list<gpu::Picture*> in, gpu::Picture*& out, DXGI_FORMAT format, int32_t rect[4],
           const float* sky = nullptr) {
    const ray_scene::Eye* eye = ray_scene::View();
    if (!eye || !view::Ensure(context, out, target.w, target.h, format)) return false;
    Constants c{.eye = *eye};
    if (sky) std::copy(sky, sky + 3, c.sky);
    if (!view::Fit(c.eye.view, target, rect)) return false;
    ray_scene::Pass pass{
        .hlsl = &kHlsl, .ps = ps, .in = {}, .out = out, .constants = &c, .bytes = sizeof(c), .rect = rect};
    std::copy(in.begin(), in.end(), pass.in);
    return ray_scene::Run(context, pass);
}

}  // namespace

namespace ray_reflections {

gpu::Picture* FindRoad(gpu::RenderContext& context, const gpu::TargetBase& target, gpu::Picture* depth,
                       gpu::Picture* scene, gpu::Picture* road, gpu::Picture* faces, const float sky[3]) {
    int32_t rect[4];
    if (!faces && !(faces = view::Ensure(context, g_none, 1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT))) return nullptr;
    const DXGI_FORMAT format = DXGI_FORMAT_R32G32B32A32_FLOAT;  // for Packed
    return Trace(context, "find", target, {depth, scene, road, faces}, g_road, format, rect, sky) ? g_road : nullptr;
}

void DrawCars(gpu::RenderContext& context, const gpu::State& state) {
    if (!ray_tracing::CarReflections()) return;
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (!picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    gpu::Picture* ahead = context.ReadTarget(*depth);
    gpu::Picture* seen = context.CopyTarget(*picture);
    gpu::PassInfo pass{.hlsl = kCopy, .ps = "copy", .blend = gpu::PassBlend::Over};
    if (!ahead || !seen ||
        !Trace(context, "cars", *picture, {ahead, seen}, g_cars, DXGI_FORMAT_R16G16B16A16_FLOAT, pass.rect))
        return;
    pass.in[0] = g_cars;
    context.RunPass(pass, *picture);
}

void Reset() { g_road = g_cars = g_none = nullptr; }

}  // namespace ray_reflections
