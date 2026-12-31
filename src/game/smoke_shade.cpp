// The cells are layers of a picture side by side, four in a row. Each ball of smoke is added to every layer it reaches, as
// a square its vertex shader places. The lights of a frame are worked out before its smoke is known, so they find that of
// the one before, which stands in the world where it was.
#include "game/smoke_shade.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

#include "common/effects.h"
#include "game/view.h"
#include "xdk/d3d8.h"

using namespace scene;

namespace {

constexpr uint32_t kWide = 128, kHigh = 16, kTiles = 4;  // cells, and layers in a row; as in SMOKE_HLSL
constexpr float kCell = 0.75f;
constexpr float kBelow = 4;           // metres under the middle of the smoke where the cells begin
constexpr float kAhead = 26;          // metres from the camera to the middle of them
constexpr uint32_t kLayers = 7;       // that a ball can reach
constexpr size_t kMost = 480;         // balls of one pass
constexpr float kLeastRadius = 0.6f;  // smaller ones are spread over as much
constexpr uint64_t kOld = 3;          // frames after which it is no longer there

struct Constants {
    float base[3], unused;
    struct {
        float place[3], radius, density, unused[3];
    } balls[kMost];
};
static_assert(sizeof(Constants) <= gpu::kPassBytes);

struct Head {
    float base[3];
};
constexpr uint32_t kHeadFloats = sizeof(Head) / sizeof(float), kBallFloats = sizeof(smoke_shade::Ball) / sizeof(float);

const char* const kHlsl = R"(
cbuffer B : register(b1) {
    float3 base; float unused;
    float4 balls[960];
};
static const float CELL = 0.75;
static const uint WIDE = 128, HIGH = 16, TILES = 4, LAYERS = 7;

float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}
float4 none(float4 p : SV_Position) : SV_Target { return 0; }

struct Out {
    float4 at : SV_Position;
    nointerpolation float4 ball : BALL;  // in cells: across, along, its layer's place in it, squared, and radius
    nointerpolation float3 tile : TILE;  // and how thick the ball is
};
Out place(uint id : SV_VertexID) {
    Out o = (Out)0;
    uint which = id / 6 / LAYERS, layer = id / 6 % LAYERS, corner = id % 6;
    float4 ball = balls[which * 2];
    float3 cell = (ball.xyz - base) / CELL;
    float radius = ball.w / CELL;
    int y = int(floor(cell.y)) + int(layer) - int(LAYERS / 2);
    float off = y + 0.5 - cell.y;
    o.at = float4(2, 2, 0, 1);
    if (y < 0 || y >= int(HIGH) || abs(off) >= radius) return o;
    float2 side = float2(corner == 1 || corner == 2 || corner == 4 ? 1 : -1, corner == 2 || corner == 4 || corner == 5 ? 1 : -1);
    float2 tile = float2(uint(y) % TILES, uint(y) / TILES) * WIDE;
    float2 at = clamp(cell.xz + side * (radius + 1), 0, WIDE);
    o.at = float4((tile + at) / (TILES * WIDE) * float2(2, -2) + float2(-1, 1), 0, 1);
    o.ball = float4(cell.xz, off * off / (radius * radius), radius);
    o.tile = float3(tile, balls[which * 2 + 1].x);
    return o;
}
// thickest in the middle: along a way right through the ball this adds up to 1.07 of its radius
float4 add(Out i) : SV_Target {
    float2 to = (i.at.xy - i.tile.xy - i.ball.xy) / i.ball.w;
    float inside = saturate(1 - dot(to, to) - i.ball.z);
    return float4(inside * inside * i.tile.z, 0, 0, 0);
}
)";

gpu::Picture* g_cells = nullptr;
smoke_shade::Map g_map{};
uint64_t g_made = 0;
bool g_sent = false;  // game thread: the last frame had some

}  // namespace

namespace smoke_shade {

bool Wanted() { return effects::g_smoke_shadows; }

void Send(const Camera& camera, std::vector<Ball>& balls) {
    const float level = std::max(std::hypot(camera.back[0], camera.back[2]), 0.01f);
    Head head;
    const float middle[] = {camera.place[0] - camera.back[0] / level * kAhead, 0,
                            camera.place[2] - camera.back[2] / level * kAhead};
    // by whole cells, or the smoke would swim in them as the camera goes
    for (size_t i : {0, 2}) head.base[i] = (std::floor(middle[i] / kCell) - float(kWide / 2)) * kCell;
    // as high as the smoke is, that near the camera first: the camera may be well above it
    float sum = 0, shares = 0;
    for (const Ball& b : balls) {
        const float x = b.place[0] - camera.place[0], z = b.place[2] - camera.place[2];
        const float share = b.thick / (100 + x * x + z * z);
        sum += b.place[1] * share, shares += share;
    }
    const float height = shares > 0 ? sum / shares : camera.place[1];
    head.base[1] = std::floor((height - kBelow) / kCell) * kCell;
    std::erase_if(balls, [&](const Ball& b) {
        for (size_t i = 0; i < 3; i++) {
            const float at = b.place[i] - head.base[i], room = float(i == 1 ? kHigh : kWide) * kCell;
            if (at < -b.radius || at > room + b.radius) return true;
        }
        return false;
    });
    if (balls.empty() && !g_sent) return;
    g_sent = !balls.empty();
    std::vector<float> values(kHeadFloats + balls.size() * kBallFloats);
    std::memcpy(values.data(), &head, sizeof(head));
    if (!balls.empty()) std::memcpy(values.data() + kHeadFloats, balls.data(), balls.size() * sizeof(Ball));
    d3d::Post(scene::kSmokeShade, values.data(), uint32_t(values.size()));
}

void Make(gpu::RenderContext& context, const float* values, uint32_t count) {
    g_map = {};
    if (count <= kHeadFloats) return;
    constexpr uint32_t kSide = kWide * kTiles;
    if (!view::Ensure(context, g_cells, kSide, kSide, DXGI_FORMAT_R16_FLOAT)) return;
    static Constants c;
    std::memcpy(c.base, values, sizeof(c.base));
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "none", .constants = &c, .bytes = 32};
    if (!context.RunPass(pass, *g_cells)) return;
    pass.vs = "place";
    pass.ps = "add";
    pass.blend = gpu::PassBlend::Add;
    std::copy_n(values, 3, g_map.base);
    std::ranges::fill(g_map.low, 1e9f);
    std::ranges::fill(g_map.high, -1e9f);
    const size_t all = (count - kHeadFloats) / kBallFloats;
    for (size_t first = 0; first < all; first += kMost) {
        const size_t some = std::min(all - first, kMost);
        for (size_t i = 0; i < some; i++) {
            Ball b;
            std::memcpy(&b, values + kHeadFloats + (first + i) * kBallFloats, sizeof(b));
            const float radius = std::max(b.radius, kLeastRadius), share = b.radius / radius;
            std::copy_n(b.place, 3, c.balls[i].place);
            c.balls[i].radius = radius;
            c.balls[i].density = b.thick * share * share / (1.07f * radius);
            for (size_t k = 0; k < 3; k++) {
                g_map.low[k] = std::min(g_map.low[k], b.place[k] - radius - kCell);
                g_map.high[k] = std::max(g_map.high[k], b.place[k] + radius + kCell);
            }
        }
        pass.bytes = offsetof(Constants, balls) + some * sizeof(c.balls[0]);
        pass.vertices = uint32_t(some * kLayers * 6);
        if (!context.RunPass(pass, *g_cells)) return;
    }
    g_map.on = 1;
    g_made = context.Presents();
}

gpu::Picture* Find(gpu::RenderContext& context, Map& map) {
    const bool there = Wanted() && g_cells && g_map.on > 0 && context.Presents() <= g_made + kOld;
    map = there ? g_map : Map{};
    return there ? g_cells : nullptr;
}

void Reset() {
    g_cells = nullptr;
    g_map = {};
}

}  // namespace smoke_shade
