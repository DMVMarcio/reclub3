// Shadows of a light as far as the sun are all alike: over any place the city is dark up to a height, which is that of
// what stands towards the light less what the light comes down on its way. So one picture of the land, turned to the
// light, holds the shadow of every building on everything: a wall, a car or the air between two roofs is lit when it is
// higher than its place there says. The light does not move, and the picture is made once for each city and hour.
#include "game/city_shade.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "game/city_shape.h"
#include "game/view.h"

namespace {

constexpr uint32_t kSide = 3072;
constexpr float kWider = 1.38f;  // than the city's own square, which is turned in it
constexpr float kFar = 1200;     // metres that anything throws a shadow
constexpr float kComes = 1.5f;   // seconds the light of a new city takes to come up

struct Constants {
    city_shade::Land land;
    float shape_middle[2], shape_size;
    float step;  // texels
};

const char* const kHlsl = R"(
cbuffer B : register(b1) {
    float2 middle; float2 along; float size; float steep; float2 unused;
    float2 shape_middle; float shape_size; float step_;
};
Texture2D<float4> from : register(t0);
SamplerState point_ : register(s1);

float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}

// the city turned to the light. A wall is one cell thick: the highest of some looks around, or it would have holes
float4 turn(float4 p : SV_Position) : SV_Target {
    uint wide, tall;
    from.GetDimensions(wide, tall);
    float2 to = (p.xy / SIDE - 0.5) * size;
    float2 at = middle + along * to.x + float2(-along.y, along.x) * to.y;
    float2 uv = (at - shape_middle) / shape_size + 0.5;
    if (any(uv < 0) || any(uv > 1)) return float4(NOWHERE, 0, 0, 0);
    float most = NOWHERE;
    for (int i = 0; i < 4; i++)
        most = max(most, from.SampleLevel(point_, uv + (float2(i & 1, i >> 1) - 0.5) * 0.7 / wide, 0).r);
    return float4(most, 0, 0, 0);
}

// what stands within twice as far as was looked before, and how far the highest shadow comes from
float4 further(float4 p : SV_Position) : SV_Target {
    int2 here = int2(p.xy);
    float2 own = from.Load(int3(here, 0)).rg;
    int2 there = here + int2(int(step_), 0);
    if (there.x >= int(SIDE)) return float4(own, 0, 0);
    float2 other = from.Load(int3(there, 0)).rg;
    float metres = step_ * size / SIDE;
    other = float2(other.r - metres * steep, other.g + metres);
    return float4(other.r > own.r ? other : own, 0, 0);
}
)";

const std::string& Source() {
    static const std::string source = "#define SIDE " + std::to_string(kSide) + ".0\n#define NOWHERE " +
                                      std::to_string(city_shape::kNowhere) + "\n" + kHlsl;
    return source;
}

gpu::Picture* g_shade = nullptr;
city_shade::Land g_land{};
scene::Vec3 g_way{};
uint32_t g_city = 0;
std::chrono::steady_clock::time_point g_began;

bool Make(gpu::RenderContext& context, const gpu::Picture* heights, const city_shape::Land& city,
          const scene::Vec3& way) {
    float flat = std::hypot(way[0], way[2]);
    Constants c{.land = {.middle = {city.middle[0], city.middle[1]},
                         .along = {way[0] / flat, way[2] / flat},
                         .size = city.size * kWider,
                         .steep = way[1] / flat,
                         .known = 1},
                .shape_middle = {city.middle[0], city.middle[1]},
                .shape_size = city.size};
    gpu::Picture *own = nullptr, *other = nullptr;
    constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_R16G16_FLOAT;
    bool made =
        view::Ensure(context, own, kSide, kSide, kFormat) && view::Ensure(context, other, kSide, kSide, kFormat);
    gpu::PassInfo pass{.hlsl = Source().c_str(), .ps = "turn", .in = {heights}, .constants = &c, .bytes = sizeof(c)};
    made = made && context.RunPass(pass, *own);
    pass.ps = "further";
    for (c.step = 1; made && c.step * c.land.size / kSide < kFar; c.step *= 2) {
        pass.in[0] = own;
        made = context.RunPass(pass, *other);
        std::swap(own, other);
    }
    if (other) context.ReleasePicture(other);
    if (!made && own) context.ReleasePicture(own);
    if (!made) return false;
    if (g_shade) context.ReleasePicture(g_shade);
    g_shade = own;
    g_land = c.land;
    return true;
}

}  // namespace

namespace city_shade {

gpu::Picture* Find(gpu::RenderContext& context, const scene::Vec3& way, Land& land) {
    city_shape::Land city{};
    uint32_t number = 0;
    const gpu::Picture* heights = city_shape::Heights(context, city, number);
    land = {};
    if (!heights) return nullptr;
    auto now = std::chrono::steady_clock::now();
    if (!g_shade || number != g_city || way != g_way) {
        if (!Make(context, heights, city, way)) return nullptr;
        if (number != g_city) g_began = now;
        g_city = number;
        g_way = way;
    }
    land = g_land;
    land.known = std::clamp(std::chrono::duration<float>(now - g_began).count() / kComes, 0.0f, 1.0f);
    return g_shade;
}

void Reset() { g_shade = nullptr; }

}  // namespace city_shade
