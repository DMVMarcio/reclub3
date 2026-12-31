// The console draws the buildings around the car, a sky and lines of light in a picture of 256 x 256 that every car
// reflects, with neither smoothed edges nor smaller copies of it. Curved panels squeeze it into few pixels, so floors and
// lines turn into hard stripes that run and flicker over a moving car. Blurred once, it reads as paint.
#include "game/paint_map.h"

#include "common/effects.h"
#include "game/city_mirror.h"
#include "game/scene.h"
#include "game/view.h"
#include "gpu/state.h"
#include "xdk/d3d8.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

struct Constants {
    float step[2];  // one pixel along the pass's direction
    float spread;   // the blur's deviation, in pixels
    float unused;
};

constexpr float kSpread = 2;  // the same, in the console's pixels

const char* const kHlsl = R"(
cbuffer B : register(b1) { float2 along; float spread; float unused; };
Texture2D<float4> picture : register(t0);

float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}

// alpha too: it says how much each place reflects
float4 blur(float4 p : SV_Position) : SV_Target {
    int2 size;
    picture.GetDimensions(size.x, size.y);
    int reach = int(ceil(spread * 2.5));
    float4 sum = 0;
    float weights = 0;
    for (int i = -reach; i <= reach; i++) {
        float weight = exp(-0.5 * i * i / (spread * spread));
        sum += picture.Load(int3(clamp(int2(p.xy) + int2(along) * i, 0, size - 1), 0)) * weight;
        weights += weight;
    }
    return sum / weights;
}
)";

gpu::Picture* g_across = nullptr;  // blurred in one direction

// The console paints a hard dot of four pixels in it for each lamp around, white, green and red, last of all: discs on
// the paint and the glass. With Lights on Cars each lamp shines there by itself, else they are blurred with the rest
constexpr uint32_t kGlows = 0x50710C, kDots = 0x2C0;  // the glows of lights, and how many dots wait
constexpr uint32_t kSettings = 0x53F2E0, kPlayers = 0x50;

bool DotsFollow() { return !effects::g_car_shine && R32(R32(kGlows) + kDots) && R32(R32(kSettings) + kPlayers) == 1; }

}  // namespace

// draws the dots, thiscall of the glows
X86_EXTERN_FUNC(__imp__sub_00095F00);
X86_FUNC(sub_00095F00) {
    if (effects::g_car_shine) {
        W32(ctx.ecx + kDots, 0);
        return Return(ctx, 0, 0);
    }
    bool blurs = (paint_map::Wanted() || city_mirror::Wanted()) && DotsFollow();
    __imp__sub_00095F00(ctx, base);
    if (blurs) d3d::Post(scene::kPaintMap);
}

namespace paint_map {

bool Wanted() { return effects::g_car_reflections && effects::g_soft_car_reflections; }

void Send() {
    if (!DotsFollow()) d3d::Post(scene::kPaintMap);
}

void Draw(gpu::RenderContext& context, const gpu::State& state) {
    gpu::TargetBase* target = context.FindTarget(state.rt, false);
    if (!target) return;
    gpu::Picture* made = context.ReadTarget(*target);
    if (!made || !view::Ensure(context, g_across, target->w, target->h, DXGI_FORMAT_R8G8B8A8_UNORM)) return;
    Constants c{.step = {1, 0}, .spread = kSpread * float(target->w) / float(target->gw)};
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "blur", .in = {made}, .constants = &c, .bytes = sizeof(c)};
    if (!context.RunPass(pass, *g_across)) return;
    c.step[0] = 0;
    c.step[1] = 1;
    pass.in[0] = g_across;
    context.RunPass(pass, *target);
}

void Reset() { g_across = nullptr; }

}  // namespace paint_map
