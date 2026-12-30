// Light that bounces. On the console a neon sign is a bright texture and no more: the street before it stays grey.
//
// For each place the picture shows, what is around it and how bright that is comes from the picture too: along a few
// lines from its pixel, whatever rises over the surface sends it light by how much of the sky over it that takes up
// (after Jimenez et al., "Practical Realtime Strategies for Accurate Indirect Occlusion", 2016). With ray tracing the
// city itself tells (ray_bounce.cpp). Either is found at half the size of the picture, in sixteen ways in each 4 x 4
// pixels and in others in each frame, gathered over the last ones (steady_light.h), evened out along each surface and
// laid on it in the surface's own colour.
#include "game/bounced_light.h"

#include <cmath>
#include <cstring>

#include "common/effects.h"
#include "common/ray_tracing.h"
#include "game/bounce_hlsl.h"
#include "game/light_hlsl.h"
#include "game/materials.h"
#include "game/ray_bounce.h"
#include "game/steady_light.h"
#include "game/view.h"
#include "xdk/d3d8.h"

namespace {

struct Constants {
    view::View view;
    float up[3];  // the world's, as the camera sees it
    float strength;
    float pixels_per_slope, frame, unused[2];
};
// what is sent for a frame
struct Sent {
    Constants constants;
    steady_light::Past past;
};
constexpr uint32_t kFloats = sizeof(Sent) / sizeof(float);

const char* const kHlsl = VIEW_HLSL("float3 up; float strength; float pixels_per_slope; float frame; float2 unused;")
    LIGHT_HLSL FACES_HLSL BOUNCE_HLSL STEADY_HLSL R"(
Texture2D<float4> faces : register(t1);
Texture2D<float4> second_picture : register(t2);
Texture2D<float4> third_picture : register(t3);
SamplerState smooth_ : register(s0);

static const float FADE = 90, FAR = 160;  // metres ahead, where it begins to go and is gone
static const float RADIUS = 24;           // metres that light is looked for around a place
static const float WIDEST = 0.6;         // and of the picture's height
static const int SLICES = 2, STEPS = 10;
static const float PI = 3.14159265;
static const float UNSEEN = 2.5;          // times what is found, for all that the picture does not show
static const float MOST = 0.45;           // the most it adds

float4 face(float4 p : SV_Position) : SV_Target {
    float2 at = Whole(p.xy);
    float3 place = Place(at);
    return float4(Packed(Normal(at, place)), min(-place.z, 60000), 0);
}

// the picture as light, a quarter of its size, and that a quarter again
float4 quarter(float4 p : SV_Position) : SV_Target {
    float3 sum = 0;
    int2 corner = int2(p.xy) * 4;
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            sum += Sent(min(faces.Load(int3(clamp(corner + int2(x, y), first, last), 0)).rgb, 2));
    return float4(sum / 16, 0);
}
float4 again(float4 p : SV_Position) : SV_Target {
    float3 sum = 0;
    int2 corner = int2(p.xy) * 4;
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) sum += faces.Load(int3(corner + int2(x, y), 0)).rgb;
    return float4(sum / 16, 0);
}

float3 Around(float2 at, float away) {
    float2 size;
    if (away < 40) {
        second_picture.GetDimensions(size.x, size.y);
        return second_picture.SampleLevel(smooth_, at / 4 / size, 0).rgb;
    }
    third_picture.GetDimensions(size.x, size.y);
    return third_picture.SampleLevel(smooth_, at / 16 / size, 0).rgb;
}

// the place a pixel of `faces` shows
float3 There(int2 half_, float away) { return float3((Whole(half_ + 0.5) - middle) / scale * float2(wide, high), -1) * away; }

float4 find(float4 p : SV_Position) : SV_Target {
    float4 mine = faces.Load(int3(p.xy, 0));
    if (mine.z > FAR) return 0;
    float2 pixel = Whole(p.xy);
    float3 at = There(int2(p.xy), mine.z), normal = Unpacked(mine.xy);
    float turn = Other(Turn(p.xy), frame), begin = Other(Begin(p.xy), frame);
    float reach = min(RADIUS * pixels_per_slope / mine.z, WIDEST * (last.y - first.y));
    float3 sum = 0;
    for (int i = 0; i < SLICES * 2; i++) {
        float angle = (i + turn) * PI / SLICES;
        float2 toward = float2(cos(angle), sin(angle));
        float risen = 0;  // the sine of how high over the surface things reach so far
        for (int j = 0; j < STEPS; j++) {
            float s = (j + begin) / STEPS, off = max(s * s * reach, 2 + 2 * j);
            float2 there = pixel + toward * off;
            if (any(there < first) || any(there > last)) break;
            float4 other = faces.Load(int3(there / 2, 0));
            float3 to = There(int2(there / 2), other.z) - at;
            float far = length(to);
            to /= max(far, 1e-3);
            float height = dot(to, normal);
            float near = saturate(2 - 2 * far / RADIUS);
            if (height <= risen + 0.01 || near <= 0) continue;
            float shows = smoothstep(-0.05, 0.3, dot(Unpacked(other.xy), -to));
            // what is found far over the last thing may be small and hang free: only as much of the way there is taken for
            // filled as lies between two steps
            float low = max(risen, height - 0.45);
            float share = height * height - low * low;
            sum += Around(there, off) * share * shows * near;
            risen = lerp(risen, height, near);
        }
    }
    return float4(sum * (UNSEEN / (SLICES * 2)), 0);
}

// neighbours on the same surface, as far as they are on the plane the pixel shows
float Same(float3 at, float3 normal, float away, int2 half_) {
    float4 other = faces.Load(int3(half_, 0));
    float off = abs(dot(normal, There(half_, other.z) - at));
    return saturate(1 - off / (0.06 + 0.012 * away)) * saturate(dot(Unpacked(other.xy), normal) * 2 - 0.6);
}

float3 Even(float2 p, int from, int to, int apart) {
    float4 mine = faces.Load(int3(p, 0));
    if (mine.z > FAR) return 0;
    float3 at = There(int2(p), mine.z), normal = Unpacked(mine.xy), sum = 0;
    int2 low = int2(first / 2), high_ = int2(last / 2);
    float weights = 1e-4;
    for (int y = from; y <= to; y++) {
        for (int x = from; x <= to; x++) {
            int2 there = clamp(int2(p) + int2(x, y) * apart, low, high_);
            float weight = Same(at, normal, mine.z, there) + 1e-3;
            sum += second_picture.Load(int3(there, 0)).rgb * weight;
            weights += weight;
        }
    }
    return sum / weights;
}
float4 even(float4 p : SV_Position) : SV_Target { return float4(Even(p.xy, -2, 1, 1), 0); }
float4 evener(float4 p : SV_Position) : SV_Target { return float4(Even(p.xy, -1, 1, 4), 0); }

float4 lay(float4 p : SV_Position) : SV_Target {
    float3 at = Place(p.xy);
    float away = -at.z;
    if (away > FAR) return 0;
    float3 normal = Normal(p.xy, at), sum = 0;
    float2 half_ = p.xy / 2 - 0.5;
    int2 corner = int2(floor(half_)), low = int2(first / 2), high_ = int2(last / 2);
    float weights = 1e-4;
    for (int y = -1; y < 3; y++) {
        for (int x = -1; x < 3; x++) {
            int2 there = clamp(corner + int2(x, y), low, high_);
            float2 tent = saturate(1 - abs(corner + int2(x, y) - half_) / 2);
            float weight = tent.x * tent.y * (Same(at, normal, away, there) + 1e-3);
            sum += second_picture.Load(int3(there, 0)).rgb * weight;
            weights += weight;
        }
    }
    float3 seen = third_picture.Load(int3(p.xy, 0)).rgb;
    float3 more = Own(seen, dot(normal, up)) * sum / weights * strength;
    more /= 1 + max(more.r, max(more.g, more.b)) / MOST;
    more *= saturate((FAR - away) / (FAR - FADE));
    // half a step of noise: a slope this soft shows its steps in 8 bits
    more += (frac(52.9829189 * frac(dot(floor(p.xy), float2(0.06711056, 0.00583715)))) - 0.5) / 255 * (more.g > 0.002);
    return float4(max(saturate(1 - seen) * more, 0), 0);
}
)";

constexpr float kStrength = 5;  // at 100%

gpu::Picture *g_faces = nullptr, *g_found = nullptr, *g_even = nullptr;  // half the picture's size
gpu::Picture *g_quarter = nullptr, *g_again = nullptr;
steady_light::Kept g_kept;

bool Make(gpu::RenderContext& context, uint32_t w, uint32_t h) {
    constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
    auto part = [&](gpu::Picture*& kept, uint32_t by) {
        return view::Ensure(context, kept, (w + by - 1) / by, (h + by - 1) / by, kFormat) != nullptr;
    };
    return part(g_faces, 2) && part(g_found, 2) && part(g_even, 2) && part(g_quarter, 4) && part(g_again, 16);
}

}  // namespace

namespace bounced_light {

bool Wanted() { return effects::g_bounced_light || ray_tracing::Bounce(); }

void Send(const scene::Camera& c) {
    Sent values{.constants = {.view = view::Of(c),
                              .up = {c.right[1], c.up[1], c.back[1]},
                              .strength = kStrength * float(effects::g_bounced_light_percent) / 100},
                .past = steady_light::Of(c)};
    d3d::Post(scene::kBouncedLight, reinterpret_cast<const float*>(&values), kFloats);
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (count != kFloats || !picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    gpu::Picture* read = context.ReadTarget(*depth);
    gpu::Picture* seen = context.CopyTarget(*picture);
    if (!read || !seen || !Make(context, picture->w, picture->h)) return;

    Sent sent;
    std::memcpy(&sent, values, sizeof(sent));
    Constants& c = sent.constants;
    c.frame = sent.past.frame;
    int32_t whole[4];
    if (!view::Fit(c.view, *picture, whole)) return;
    c.pixels_per_slope = std::abs(c.view.scale[1]) / c.view.high;
    auto run = [&](const char* ps, gpu::Picture& out, std::initializer_list<gpu::Picture*> in) {
        gpu::PassInfo pass{.hlsl = kHlsl, .ps = ps, .in = {read}, .constants = &c, .bytes = sizeof(c)};
        std::copy(in.begin(), in.end(), pass.in + 1);
        return context.RunPass(pass, out);
    };
    if (!run("face", *g_faces, {})) return;
    if (!ray_tracing::Bounce() || !ray_bounce::Find(context, *picture, read, seen, g_faces, c.frame, *g_found)) {
        if (!run("quarter", *g_quarter, {seen}) || !run("again", *g_again, {g_quarter}) ||
            !run("find", *g_found, {g_faces, g_quarter, g_again}))
            return;
    }
    gpu::Picture* gathered = steady_light::Gather(context, g_kept, c.view, sent.past, *g_faces, *g_found);
    if (!gathered) return;
    if (!run("even", *g_even, {g_faces, gathered}) || !run("evener", *g_found, {g_faces, g_even})) return;
    gpu::PassInfo pass{.hlsl = kHlsl,
                       .ps = "lay",
                       .in = {read, g_faces, g_found, seen},
                       .constants = &c,
                       .bytes = sizeof(c),
                       .blend = gpu::PassBlend::Add};
    std::copy(whole, whole + 4, pass.rect);
    context.RunPass(pass, *picture);
}

void Reset() {
    g_faces = g_found = g_even = g_quarter = g_again = nullptr;
    g_kept = {};
}

}  // namespace bounced_light
