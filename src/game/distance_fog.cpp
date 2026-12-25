// Fog between the camera and the city, worked out from the depth of the picture. The console's reaches 1300 to 1700 m
// away and is hardly seen; its colour, which the game sets for each city, time and weather, is the one used here.
//
// It goes in once the city and its cars are lit and before the glows of their lamps, which shine through it.
#include "game/distance_fog.h"

#include <cstring>

#include "common/effects.h"
#include "game/view.h"
#include "gpu/state.h"
#include "xdk/d3d8.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr uint32_t kConditions = 0x53F2E0, kWeather = 0x8;  // pointer; 0 clear, 1 cloudy, 2 rainy
constexpr float kDensity[] = {0.0028f, 0.0042f, 0.0060f};   // of each, per metre at the camera's height

struct Constants {
    view::View view;
    float up[3], density;  // the world's, as the camera sees it
    float colour[3], unused;
};
constexpr uint32_t kFloats = sizeof(Constants) / sizeof(float);

const char* const kHlsl = VIEW_HLSL("float3 up; float density; float3 colour; float unused;") R"(
static const float HEIGHT = 25;   // metres up in which it thins to a third
static const float MOST = 0.6;   // the farthest lights and signs still show

float4 fog(float4 p : SV_Position) : SV_Target {
    float3 at = Place(p.xy);
    float far = length(at), climb = dot(at, up) / HEIGHT;
    // the fog along the way, whose density falls with the height; below the camera it no longer thickens
    float thick = far * density * (climb > 1e-3 ? (1 - exp(-climb)) / climb : 1);
    float amount = MOST * (1 - exp(-thick));
    // a dark slope this long shows its steps in 8 bits: noise of one step hides them
    amount += (frac(52.9829189 * frac(dot(floor(p.xy), float2(0.06711056, 0.00583715)))) - 0.5) / 128;
    // the game's colour is close to the sky's; the darker the hour, the more of the light in the fog is the city's
    float3 lit = colour * pow(max(max(colour.r, max(colour.g, colour.b)), 0.01), -0.4);
    return float4(lit, saturate(amount));
}
)";

}  // namespace

namespace distance_fog {

bool Wanted() { return effects::g_distance_fog; }

void Send(const scene::Camera& c) {
    uint32_t conditions = R32(kConditions), weather = conditions ? R32(conditions + kWeather) : 0;
    Constants values{.view = view::Of(c),
                     .up = {c.right[1], c.up[1], c.back[1]},
                     .density = kDensity[weather < std::size(kDensity) ? weather : 0]};
    d3d::Post(scene::kFog, reinterpret_cast<const float*>(&values), kFloats);
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (count != kFloats || !picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    gpu::Picture* read = context.ReadTarget(*depth);
    if (!read) return;

    Constants c;
    std::memcpy(&c, values, sizeof(c));
    uint32_t colour = state.rs[gpu::kRsFogColor];
    for (int i = 0; i < 3; i++) c.colour[i] = float(colour >> (16 - 8 * i) & 0xFF) / 255;
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "fog", .in = {read}, .constants = &c, .bytes = sizeof(c)};
    pass.blend = gpu::PassBlend::Alpha;
    if (view::Fit(c.view, *picture, pass.rect)) context.RunPass(pass, *picture);
}

}  // namespace distance_fog
