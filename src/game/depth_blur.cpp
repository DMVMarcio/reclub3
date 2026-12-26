#include "game/depth_blur.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "common/effects.h"
#include "game/race_cars.h"
#include "game/replay.h"
#include "game/weather.h"

using namespace scene;

namespace {

constexpr float kFarthest = 90;   // metres at which a car is still what is filmed
constexpr float kOnCar = 0.6f;    // metres from its box
constexpr float kFollows = 0.2f;  // seconds the lens takes to a car nearer or farther
constexpr float kCut = 12;        // metres the camera cannot go in a frame

const char* const kHlsl = VIEW_HLSL(R"(
    float ahead; float strength; float most; float unused;
)") R"(
Texture2D<float4> picture : register(t1);
Texture2D<float4> soft : register(t2);
SamplerState smooth : register(s0);

// how wide a point spreads, in pixels: nothing within the length of a car
float Spread(float far) {
    float off = max(abs(far - ahead) - 2.6, 0);
    return min(most * strength * off / far * saturate(9 / ahead + 0.25), most);
}

// Half the size: what of the places around reaches this one. What is behind the focus stays behind what is before it
float4 gather(float4 p : SV_Position) : SV_Target {
    float2 whole;
    picture.GetDimensions(whole.x, whole.y);
    float2 at = clamp(p.xy * 2, first, last);
    float here = Ahead(at), mine = Spread(here);
    float3 sum = min(picture.SampleLevel(smooth, at / whole, 0).rgb, 6);
    float weights = 1, over = 0, taken = 0;
    static const float TURN = 2.39996323;
    float angle = Turn(p.xy) * 6.2832, step = most * 0.11;
    [loop] for (float away = step; away < most; away += step * step * 1.1 / away) {
        angle += TURN;
        float2 there = clamp(at + float2(cos(angle), sin(angle)) * away, first, last);
        float far = Ahead(there), its = Spread(far);
        if (far > here) its = min(its, mine * 2);
        float reaches = smoothstep(away - 1, away + 1, its);
        // lamps out of focus are discs, not smudges: what is bright counts for more
        float3 c = min(picture.SampleLevel(smooth, there / whole, 0).rgb, 6);
        float weight = reaches * (1 + 2 * smoothstep(0.7, 1.5, max(c.r, max(c.g, c.b))));
        sum += c * weight;
        weights += weight;
        over += far < here - 0.5 ? reaches : 0;
        taken++;
    }
    return float4(sum / weights, saturate(over / max(taken, 1) * 2.5));
}

float4 focus(float4 p : SV_Position) : SV_Target {
    float4 sharp = picture.Load(int3(p.xy, 0));
    float2 size;
    soft.GetDimensions(size.x, size.y);
    // each place looked in directions of its own: together with those next to it the grain goes
    float3 blurred = 0;
    float weights = 0, over = 0;
    for (int y = -1; y <= 1; y++) {
        for (int x = -1; x <= 1; x++) {
            float2 by = float2(x, y);
            float4 near = soft.SampleLevel(smooth, (p.xy / 2 + by * 1.5) / size, 0);
            over += near.a / 9;
            // what is sharp stays out of what is not
            float spread = Spread(Ahead(clamp(p.xy + by * 3, first, last)));
            float weight = all(by == 0) ? 1 : max(smoothstep(1, 3, spread), near.a);
            blurred += near.rgb * weight;
            weights += weight;
        }
    }
    blurred /= weights;
    float much = max(smoothstep(0.6, 2.2, Spread(Ahead(p.xy))), over);
    return float4(lerp(sharp.rgb, blurred, much), sharp.a);
}
)";

struct Constants {
    view::View view;
    float ahead, strength, most, unused;
};

gpu::Picture *g_soft = nullptr, *g_shown = nullptr;

float g_ahead = 10, g_seconds = 0;
Vec3 g_place{};

// the car in the middle of the picture, or the nearest to it; negative when there is none
float Subject(const Camera& camera) {
    float found = -1, best = std::numeric_limits<float>::max();
    for (const race_cars::Car& car : race_cars::List()) {
        // a camera on a car, or in it, films the road
        const Vec3 from = camera.place - car.place;
        const float across = Dot(from, car.axes[0]), along = Dot(from, car.axes[2]);
        if (across > car.low[0] - kOnCar && across < car.high[0] + kOnCar && along > car.low[2] - kOnCar &&
            along < car.high[2] + kOnCar)
            return -1;
        Vec3 to = car.place + car.axes[1] * 0.6f - camera.place;
        float ahead = -Dot(to, camera.back);
        if (ahead < 1 || ahead > kFarthest) continue;
        float aside = std::hypot(Dot(to, camera.right) / camera.wide, Dot(to, camera.up) / camera.high) / ahead;
        float score = aside + ahead / kFarthest;
        if (aside > 1.4f || score > best) continue;
        best = score;
        found = ahead;
    }
    return found;
}

}  // namespace

namespace depth_blur {

bool Wanted() { return effects::g_depth_blur && replay::Running(); }

Focus Of(const Camera& camera) {
    float now = weather::Seconds(), passed = now - std::exchange(g_seconds, now);
    Vec3 way = camera.place - std::exchange(g_place, camera.place);
    if (!Wanted()) return {.ahead = g_ahead, .strength = 0};
    float ahead = Subject(camera);
    if (ahead < 0) return {.ahead = g_ahead, .strength = 0};
    bool cut = Dot(way, way) > kCut * kCut || passed < 0 || passed > 0.5f;
    g_ahead += (ahead - g_ahead) * (cut ? 1 : 1 - std::exp(-passed / kFollows));
    return {.ahead = g_ahead, .strength = 1};
}

gpu::Picture* Draw(gpu::RenderContext& context, gpu::Picture& picture, gpu::Picture& depth, const view::View& scene,
                   const Focus& focus) {
    constexpr float kMost = 0.013f;  // of the picture's height
    if (!view::Ensure(context, g_soft, (picture.w + 1) / 2, (picture.h + 1) / 2, DXGI_FORMAT_R16G16B16A16_FLOAT) ||
        !view::Ensure(context, g_shown, picture.w, picture.h, DXGI_FORMAT_R16G16B16A16_FLOAT))
        return nullptr;
    Constants c{.view = scene,
                .ahead = focus.ahead,
                .strength = focus.strength,
                .most = std::max((scene.last[1] - scene.first[1] + 1) * kMost, 3.0f)};
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "gather", .in = {&depth, &picture}, .constants = &c, .bytes = sizeof(c)};
    if (!context.RunPass(pass, *g_soft)) return nullptr;
    pass.ps = "focus";
    pass.in[2] = g_soft;
    return context.RunPass(pass, *g_shown) ? g_shown : nullptr;
}

void Reset() { g_soft = g_shown = nullptr; }

}  // namespace depth_blur
