// Reflections in the wet road. The console adds to it a picture of 256 x 256 with the sky and a streak for each lamp,
// placed by hand: no building, sign or car is in it. That stays, and this adds what the screen itself shows: from each
// wet pixel, the ray that the road reflects is followed over the picture until it goes behind something.
//
// How wet each pixel is, the game writes in the picture's alpha as it draws the road, and other things write over it
// later. So the alpha and the depth are kept as soon as the road is there, and tell afterwards where it is still seen.
#include "game/wet_road.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "common/effects.h"
#include "common/ray_tracing.h"
#include "common/upscaling.h"
#include "game/materials.h"
#include "game/motion.h"
#include "game/ray_look_hlsl.h"
#include "game/ray_reflections.h"
#include "game/view.h"
#include "game/waves_hlsl.h"
#include "game/weather.h"
#include "gpu/state.h"
#include "xdk/d3d8.h"
#include "xdk/hle.h"

namespace {

struct Constants {
    view::View view;
    float up[3];   // of the world, as the camera sees it
    float soaked;  // how wet the weather has left the streets, 0 to 1
    float faces;   // 1 when materials.cpp told the relief and the puddles; the renderer's to set, like the next
    float sky[3];  // its colour over the roofs
};
constexpr uint32_t kFloats = sizeof(Constants) / sizeof(float);

const char* const kHlsl = VIEW_HLSL("float3 up; float soaked; float faces; float3 sky;") FACES_HLSL SKY_OVER_HLSL R"(
Texture2D<float4> scene : register(t1);   // for `apply`, the faces
Texture2D<float4> road : register(t2);   // how wet, and metres ahead
Texture2D<float4> found : register(t3);  // for `find`, the faces

// open water is kept as 2, unless something was drawn over it since
bool IsWater(float2 at) {
    float2 kept = road.Load(int3(at, 0)).rg;
    return kept.r > 1.5 && abs(kept.g - Ahead(at)) < 0.02 + 0.01 * kept.g;
}
)" OPEN_WATER_HLSL R"(
static const float FADE = 90, FAR = 180;   // metres ahead, where it begins to go and is gone
static const float REACH = 150;            // metres a ray goes
static const int STEPS = 32, HALVINGS = 5;
static const float STRETCH = 0.009, SPREAD = 0.002;  // how rough the water is, along the view and across it
static const float BENDS = 0.12;            // how much of the relief a reflection follows
static const float WATER_BENDS = 0.5;       // and of the waves of open water
static const float IN_DRY = 0.5;            // of the reflections, times what they are in rain
static const float WETNESS = 8;             // makes the console's faint alpha a share of the light

float4 mark(float4 p : SV_Position) : SV_Target { return float4(scene.Load(int3(p.xy, 0)).a, Ahead(p.xy), 0, 1); }
// 2 for the sea and canals, less to 1.6 where there is hardly any water: `scene` has here how much, 0 to 1, and metres
// ahead in its last number
float4 water(float4 p : SV_Position) : SV_Target {
    float4 open = scene.Load(int3(p.xy, 0));
    if (open.a <= 0 || open.r < 0) discard;
    return float4(1.6 + 0.4 * open.r, open.a, 0, 1);
}

// of the city's faces, if they are of what is at the pixel: which way it faces, and how much of a puddle it is
float4 Faces(Texture2D<float4> picture, float2 at, float3 normal) {
    float4 kept = faces > 0 ? picture.Load(int3(at, 0)) : 0;
    return kept.z > 0 ? float4(Unpacked(kept.xy), kept.w) : float4(normal, 0);
}

// how wet the weather has left a place
float Soaked(float2 at) {
    float kept = faces > 0 ? scene.Load(int3(at, 0)).z : 0;
    return kept > 0 ? kept - 1 : soaked;
}

// open water is kept as 2, and mirrors however far it is
bool IsRoad(float2 kept, float away) { return kept.r > 0 && (away < FAR || kept.r > 1.5) && abs(kept.g - away) < 0.02 + 0.01 * away; }

float4 find(float4 p : SV_Position) : SV_Target {
    float away = Ahead(p.xy);
    float2 kept = road.Load(int3(p.xy, 0)).rg;
    if (away > FAR && !IsRoad(kept, away)) return 0;
    float3 at = Place(p.xy), eye = normalize(at), normal = Normal(p.xy, at);
    float4 face = Faces(found, p.xy, normal);
    if (face.w <= 0 && !IsRoad(kept, away)) return 0;
    bool open = face.w > 1.5;  // water.cpp's, level even where the game has the sea rise
    if (open) normal = up;
    if (dot(normal, up) < 0.7) return 0;
    face.w = min(face.w, 1);

    // sixteen rays in each 4 x 4 pixels, which `apply` averages: water on asphalt draws lights out towards the viewer
    float turn = Turn(p.xy), begin = Begin(p.xy);
    float3 side = normalize(cross(eye, normal)), along = cross(normal, side);
    // still water is a mirror, and rough asphalt under a film of it bends what it shows
    float rough = 1 - 0.9 * face.w;
    normal = normalize(normal + (face.xyz - normal) * (open ? WATER_BENDS : BENDS) + along * (turn * 2 - 0.94) * STRETCH * rough +
                       side * (begin * 2 - 1) * SPREAD * rough);
    float3 ray = reflect(eye, normal);
    [branch] if (open) {
        ray = normalize(ray + up * max(0.03 - dot(ray, up), 0));
        float metres;
        float3 far_look = FarLook(p.xy, at, ray, up, sky, metres);
        return float4(far_look, Packed(1, abs(metres)));
    }
    if (dot(ray, up) <= 0) return 0;

    // over the picture, where one over the distance goes evenly
    float reach = ray.z > 0 ? min(REACH, (away - 0.5) / ray.z) : REACH;
    float3 end = at + ray * reach;
    float2 from = p.xy, by = Pixel(end) - from;
    by = abs(by) < 1e-3 ? 1e-3 : by;
    float2 room = (by > 0 ? last - from : first - from) / by;
    float whole = saturate(min(room.x, room.y));
    float near = 1 / away, far = 1 / -end.z;
    float before = 0;
    for (int i = 0; i < STEPS; i++) {
        float t = whole * (i + begin) / STEPS;
        if (1 / lerp(near, far, t) > Ahead(from + by * t)) {
            float low = before, high = t;
            for (int j = 0; j < HALVINGS; j++) {
                float mid = (low + high) / 2;
                if (1 / lerp(near, far, mid) > Ahead(from + by * mid)) high = mid; else low = mid;
            }
            float2 hit = from + by * high;
            float distance = 1 / lerp(near, far, high);
            // else it went behind something that stands closer
            if (distance - Ahead(hit) < 0.4 + 0.02 * distance) {
                float2 margin = min(hit - first, last - hit) / (0.08 * (last - first));
                float metres = length(Place(hit) - at);
                float seen = saturate(min(margin.x, margin.y)) * saturate(2 - 2 * metres / REACH);
                return float4(scene.Load(int3(hit, 0)).rgb * seen, Packed(seen, metres));
            }
        }
        before = t;
    }
    // it left the picture. Still water shows the sky then, though a roof may be there
    float2 end_at = from + by * whole;
    if (face.w <= 0 || all(abs(end_at - clamp(end_at, first + 2, last - 2)) < 0.01)) return 0;
    float share = 0.6 * face.w;
    return float4(SkyOver(sky, dot(ray, up)) * share, Packed(share, REACH));
}

// What goes over the road. `far`: how many metres from it what is reflected is, and how bright that would be without
// the asphalt's grain
float4 Reflected(float4 p, out float2 far) {
    float metres = 0;
    far = 0;
    float away = Ahead(p.xy);
    float2 kept = road.Load(int3(p.xy, 0)).rg;
    float4 own = away < FAR || kept.r > 1.5 ? Faces(scene, p.xy, up) : 0;
    float puddle = min(own.w, 1);
    // where the road is dry nothing goes over it, but the reflection around it still tells how it moves
    bool wet_here = puddle > 0 || kept.r > 0;
    if (puddle <= 0 && !IsRoad(float2(max(kept.r, 1), kept.g), away)) return 0;
    float4 sum = 0;
    float wet = 0, places = 1e-3, weights = 0;
    float grain = (last.y - first.y) / 110;
    for (int y = -2; y < 2; y++) {
        for (int x = -2; x < 2; x++) {
            int3 at = int3(clamp(p.xy + float2(x, y), first, last), 0);
            float2 there = road.Load(at).rg;
            float weight = IsRoad(there, away) ? 1 : 1e-3;
            weight *= 1.001 - abs(min(Faces(scene, at.xy, up).w, 1) - puddle);
            // still water shows shapes sharp: its rays hardly differ
            weight *= lerp(1, saturate(1.6 - length(float2(x, y))) + 1e-3, puddle);
            float4 one = found.Load(at);
            metres += Metres(one.a) * Share(one.a) * weight;
            sum += float4(one.rgb, Share(one.a)) * weight;
            weights += weight;
            // the water over a wider place, for shapes to hold together over the asphalt's grain
            float2 around = road.Load(int3(clamp(p.xy + float2(x + 0.5, y + 0.5) * grain, first, last), 0)).rg;
            float same = IsRoad(around, around.g) && around.r < 1.5 ? 1 : 0;
            wet += around.r * same;
            places += same;
        }
    }
    // more at a slant, as water does. It takes the place of the asphalt's own light, and lamps and signs stand out
    float slant = 1 - saturate(dot(-normalize(Place(p.xy)), up));
    float2 share = saturate(float2(lerp(wet / places, kept.r, 0.3), wet / places) * WETNESS) * lerp(IN_DRY, 1, Soaked(p.xy)) *
                   (0.25 + 0.75 * slant * slant * slant);
    float mirror = 0.34 + 0.66 * slant * slant * slant * slant;  // more than water has, looked at from above
    share = lerp(share, max(share, mirror), puddle);
    // open water is seen into from above, and is all mirror far away
    if (own.w > 1.5) share = OpenMirror(saturate(max(dot(-normalize(Place(p.xy)), own.xyz), 0.06))) * saturate((kept.r - 1.6) / 0.4);
    else share *= saturate((FAR - away) / (FAR - FADE));
    metres /= max(sum.a, 1e-4);
    float4 light = sum / weights;
    float bright = max(light.r, max(light.g, light.b));
    // Lamps are brighter than white and signs have strong colours. A pale car is neither, and stood out as they do its
    // reflection would be a white block where its shadow belongs
    float whole = bright / max(light.a, 0.05), pale = min(light.r, min(light.g, light.b)) / max(bright, 1e-3);
    float shines = max(smoothstep(0.85, 1.25, whole), 0.8 * smoothstep(0.4, 0.8, 1 - pale));
    float strong = own.w > 1.5 ? 1 + 0.6 * bright * shines : 0.75 + (0.05 + 0.8 * bright) * shines;
    far = float2(metres, bright * strong * share.y);
    return float4(light.rgb * strong, light.a * 0.8) * (wet_here ? share.x : 0);
}

float4 apply(float4 p : SV_Position) : SV_Target {
    float2 far;
    return Reflected(p, far);
}
// for motion.cpp
float4 mirror(float4 p : SV_Position) : SV_Target {
    float2 far;
    Reflected(p, far);
    return float4(far, 0, 1);
}
)";

gpu::Picture* g_road = nullptr;
gpu::Picture* g_found = nullptr;
gpu::Picture* g_mirrored = nullptr;
Constants g_view;
bool g_marked = false;   // the road of the view being drawn is kept
bool g_mirrors = false;  // g_mirrored is of the view being drawn

struct Targets {
    gpu::TargetBase* picture;
    gpu::TargetBase* depth;
};

bool Find(gpu::RenderContext& context, const gpu::State& state, Targets& t) {
    t = {context.FindTarget(state.rt, false), context.FindTarget(state.zs, true)};
    return t.picture && t.depth && t.picture->w == t.depth->w && t.picture->h == t.depth->h;
}

}  // namespace

namespace wet_road {

void ReadSky(const gpu::State& state, float sky[3]) {
    const uint32_t colour = state.rs[gpu::kRsFogColor];
    float most = 0.01f;
    for (int i = 0; i < 3; i++) {
        sky[i] = float(colour >> (16 - 8 * i) & 0xFF) / 255;
        most = std::max(most, sky[i]);
    }
    for (int i = 0; i < 3; i++) sky[i] *= std::pow(most, -0.4f);
}

bool Wanted() {
    return effects::g_road_reflections && (effects::g_sharp_reflections || ray_tracing::RoadReflections());
}

void SendRoad(const scene::Camera& c) {
    Constants values{.view = view::Of(c), .up = {c.right[1], c.up[1], c.back[1]}, .soaked = weather::Ground()};
    d3d::Post(scene::kWetRoad, reinterpret_cast<const float*>(&values), kFloats);
}

void SendScene() { d3d::Post(scene::kReflections); }

void Mark(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    g_marked = g_mirrors = false;
    Targets t;
    if (count != kFloats || !Find(context, state, t)) return;
    gpu::Picture* depth = context.ReadTarget(*t.depth);
    gpu::Picture* picture = context.ReadTarget(*t.picture);
    if (!depth || !picture) return;
    if (!view::Ensure(context, g_road, t.picture->w, t.picture->h, DXGI_FORMAT_R16G16_FLOAT)) return;
    std::memcpy(&g_view, values, sizeof(g_view));
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "mark", .in = {depth, picture}, .constants = &g_view, .bytes = kFloats * 4};
    g_marked = view::Fit(g_view.view, *t.picture, pass.rect) && context.RunPass(pass, *g_road);
}

bool AddWater(gpu::RenderContext& context, gpu::Picture& water) {
    if (!g_marked || g_road->w != water.w || g_road->h != water.h) return false;
    gpu::PassInfo pass{
        .hlsl = kHlsl, .ps = "water", .in = {nullptr, &water}, .constants = &g_view, .bytes = kFloats * 4};
    return context.RunPass(pass, *g_road);
}

void Draw(gpu::RenderContext& context, const gpu::State& state) {
    Targets t;
    if (!std::exchange(g_marked, false) || !Find(context, state, t)) return;
    if (t.picture->w != g_road->w || t.picture->h != g_road->h) return;
    gpu::Picture* depth = context.ReadTarget(*t.depth);
    gpu::Picture* picture = context.CopyTarget(*t.picture);
    if (!depth || !picture) return;
    if (!view::Ensure(context, g_found, t.picture->w, t.picture->h, DXGI_FORMAT_R32G32B32A32_FLOAT)) return;
    gpu::Picture* faces = materials::Faces();
    if (faces && (faces->w != g_road->w || faces->h != g_road->h)) faces = nullptr;
    g_view.faces = faces ? 1.0f : 0.0f;
    ReadSky(state, g_view.sky);
    gpu::PassInfo pass{
        .hlsl = kHlsl, .ps = "find", .in = {depth, picture, g_road, faces}, .constants = &g_view, .bytes = kFloats * 4};
    for (int i = 0; i < 2; i++) {
        pass.rect[i] = int32_t(g_view.view.first[i]);
        pass.rect[i + 2] = int32_t(g_view.view.last[i]) + 1;
    }
    gpu::Picture* found = ray_tracing::RoadReflections() ? ray_reflections::FindRoad(context, *t.picture, depth,
                                                                                     picture, g_road, faces, g_view.sky)
                                                         : nullptr;
    if (!found && !context.RunPass(pass, *g_found)) return;
    pass.ps = "apply";
    pass.in[1] = faces;
    pass.in[3] = found ? found : g_found;
    if (motion::Wanted() && view::Ensure(context, g_mirrored, t.picture->w, t.picture->h, DXGI_FORMAT_R16G16_FLOAT)) {
        pass.ps = "mirror";
        g_mirrors = context.RunPass(pass, *g_mirrored);
        pass.ps = "apply";
    }
    pass.blend = gpu::PassBlend::Over;
    context.RunPass(pass, *t.picture);
}

gpu::Picture* Road() { return g_marked ? g_road : nullptr; }
gpu::Picture* Mirrored() { return std::exchange(g_mirrors, false) ? g_mirrored : nullptr; }

void Reset() {
    g_road = g_found = g_mirrored = nullptr;
    g_marked = g_mirrors = false;
}

}  // namespace wet_road
