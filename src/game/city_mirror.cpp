// The console paints all cars of the city with one drawing: grey bands, blurred, the same in every street. Here they show
// the street they stand in. The picture has shown most of it, for what is behind the player was ahead a moment ago: its
// colours are kept by their places, in cells of a metre close by and of four farther off. How high the city stands at
// each place (city_shape.cpp) tells what is seen from the car each way, and the cells which colour it has.
//
// Both sets of cells go along with the camera and wrap around: a cell that leaves on one side comes back on the other.
#include "game/city_mirror.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "common/effects.h"
#include "common/ray_tracing.h"
#include "game/city_shape.h"
#include "game/menus.h"
#include "game/ray_look_hlsl.h"
#include "game/view.h"
#include "game/wet_road.h"
#include "xdk/d3d8.h"

using namespace scene;

namespace {

constexpr int kWide = 128, kHigh = 40, kColumns = 8;  // cells of a set, and how its layers lie in the picture
constexpr float kMetres[] = {1, 4};                   // of a cell
constexpr int kUnder[] = {8, 5};                      // layers below the camera's
constexpr uint32_t kSide = 256;                       // of what is seen from the car
constexpr uint32_t kSkySide = 128;                    // and of the sky
constexpr uint32_t kSmallSide = 64;                   // of the console's smaller copy, for tyres
constexpr uint32_t kFormat = 6;                       // of both: A8R8G8B8

struct Cells {
    float first[3];  // the corner cell
    float metres;
};
struct Eye {
    view::View view;
    float right[3], unused0, up[3], unused1, back[3], unused2, place[3], unused3;
};
struct TakeConstants {
    Eye eye;
    Cells now, before;
    float turn[4];  // where in its cell each looks this time
};
struct LookConstants {
    float eye[3], known;  // the city's heights are
    float sky[3], unused;
    city_shape::Land land;
    float unused1;
    Cells near_, far_;
};
constexpr uint32_t kFloats = sizeof(Eye) / sizeof(float);

#define CELLS_HLSL \
    R"(
static const int3 CELLS = int3(128, 40, 128);
static const int COLUMNS = 8;
int3 Slot(int3 cell) { return (cell % CELLS + CELLS) % CELLS; }
// an octahedron laid flat, straight up in the middle, by 0 to 1 across it
float3 Way(float2 flat_) {
    flat_ = flat_ * 2 - 1;
    float3 way = float3(flat_.x, 1 - abs(flat_.x) - abs(flat_.y), flat_.y);
    if (way.y < 0) way.xz = (1 - abs(way.zx)) * (way.xz >= 0 ? 1 : -1);
    return normalize(way);
}
)"

const std::string kTake = VIEW_HLSL(
    "float3 eye_right; float un0; float3 eye_up; float un1; float3 eye_back; float un2; "
    "float3 eye_place; float un3; float3 first_cell; float metres; float3 first_before; float un4; float4 turn;")
    CELLS_HLSL R"(
Texture2D<float4> picture : register(t1);
Texture2D<float4> kept : register(t2);

float4 take(float4 p : SV_Position) : SV_Target {
    int2 at = int2(p.xy);
    int3 slot = int3(at.x % CELLS.x, at.x / CELLS.x + at.y / CELLS.z * COLUMNS, at.y % CELLS.z);
    int3 cell = int3(first_cell) + Slot(slot - int3(first_cell));
    float4 old = kept.Load(int3(at, 0));
    if (any(cell < int3(first_before)) || any(cell >= int3(first_before) + CELLS)) old = 0;
    // another point of the cell each time, for a wall that only cuts a corner of it to be found
    float3 point_ = frac(turn.xyz + float3(cell.x * 0.618 + cell.y * 0.414, cell.y * 0.732 + cell.z * 0.236, cell.z * 0.571 + cell.x * 0.317));
    float3 to = (cell + point_) * metres - eye_place;
    float3 seen = float3(dot(to, eye_right), dot(to, eye_up), dot(to, eye_back));
    if (-seen.z < 1) return old;
    float2 pixel = Pixel(seen);
    if (any(pixel < first) || any(pixel > last)) return old;
    if (abs(Ahead(pixel) + seen.z) > 0.3 * metres + 0.002 * -seen.z) return old;
    float2 wide_ = abs(scale) / float2(wide, high) / -seen.z * metres * 0.25;
    float3 sum = 0;
    for (int i = 0; i < 4; i++) {
        float2 there = pixel + wide_ * float2((i & 1) * 2 - 1, (i & 2) - 1);
        sum += clamp(picture.Load(int3(clamp(there, first, last), 0)).rgb, 0, 6);
    }
    return float4(lerp(old.rgb, sum / 4, old.a > 0 ? 0.2 : 1), 1);
}

// the sky, by the way it is looked at
float4 above(float4 p : SV_Position) : SV_Target {
    float4 old = kept.Load(int3(p.xy, 0));
    if (first_before.x < -1e5) old = 0;
    float3 way = Way((p.xy + turn.xy - 0.5) / 128), seen = float3(dot(way, eye_right), dot(way, eye_up), dot(way, eye_back));
    if (way.y < 0 || -seen.z < 0.05) return old;
    float2 pixel = Pixel(seen);
    if (any(pixel < first) || any(pixel > last)) return old;
    float3 sum = 0;
    for (int i = 0; i < 4; i++) {
        float2 there = clamp(pixel + float2((i & 1) * 2 - 1, (i & 2) - 1) * 3, first, last);
        if (depth.Load(int3(there, 0)).r > 0) return old;
        sum += clamp(picture.Load(int3(there, 0)).rgb, 0, 6);
    }
    return float4(lerp(old.rgb, sum / 4, old.a > 0 ? 0.1 : 1), 1);
}
)";

const std::string kLook = std::string(R"(
cbuffer B : register(b1) {
    float3 eye; float known; float3 sky; float un0; float2 land_middle; float land_size; float un1;
    float3 near_first; float near_metres; float3 far_first; float far_metres;
};
Texture2D<float4> heights : register(t0);
Texture2D<float4> near_cells : register(t1);
Texture2D<float4> far_cells : register(t2);
Texture2D<float4> above : register(t3);
SamplerState smooth_ : register(s0);

float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}
)") + CELLS_HLSL SKY_OVER_HLSL R"(
static const int STEPS = 60;

float High(float2 at) {
    float2 there = (at - land_middle) / land_size + 0.5;
    if (known <= 0 || any(there < 0) || any(there >= 1)) return -500;
    uint wide, tall;
    heights.GetDimensions(wide, tall);
    return heights.Load(int3(there * wide, 0)).r;
}

// the colour kept at a place, and how much is known of it
float4 Kept(Texture2D<float4> cells, float3 corner, float metres, float3 at) {
    float3 from = at / metres - 0.5, base = floor(from), part = from - base;
    float4 sum = 0;
    for (int i = 0; i < 8; i++) {
        int3 by = int3(i & 1, i >> 1 & 1, i >> 2), cell = int3(base) + by;
        if (any(cell < int3(corner)) || any(cell >= int3(corner) + CELLS)) continue;
        int3 slot = Slot(cell);
        float3 share = by ? part : 1 - part;
        float4 one = cells.Load(int3(slot.x + slot.y % COLUMNS * CELLS.x, slot.z + slot.y / COLUMNS * CELLS.z, 0));
        sum += float4(one.rgb * one.a, one.a) * share.x * share.y * share.z;
    }
    return sum;
}

float4 Seen(float3 way) {
    way /= abs(way.x) + abs(way.y) + abs(way.z);
    return above.SampleLevel(smooth_, way.xz * 0.5 + 0.5, 0);
}
// what of it nobody has looked at is like the parts that were, most of all the near ones, and grows out of them slowly
float3 Sky(float3 way) {
    way = normalize(float3(way.x, max(way.y, 0.02), way.z));
    float4 own = Seen(way), sum = 0;
    float inside = 0;
    for (int n = 0; n < 8; n++) {
        float2 aside = float2(n & 1 ? 1 : -1, n & 2 ? 1 : -1) * (n < 4 ? 0.12 : 0.24);
        inside += Seen(normalize(float3(way.x + aside.x, max(way.y, 0.1), way.z + aside.y))).a / 8;
    }
    for (int i = 0; i < 24; i++) {
        float2 turned;
        sincos(i * 0.785398, turned.y, turned.x);
        float3 there = normalize(float3(turned.x, 0.12 + 0.28 * (i / 8), turned.y));
        float4 one = Seen(there);
        sum += float4(one.rgb, 1) * one.a * exp(2.5 * dot(there, way));
    }
    float3 guess = lerp(SkyOver(sky, way.y) * 0.5, sum.rgb / max(sum.a, 1e-4), saturate(sum.a * 4));
    return lerp(guess, own.rgb / max(own.a, 0.01), smoothstep(0.4, 1, inside) * saturate(own.a * 2));
}

float4 look(float4 p : SV_Position) : SV_Target {
    float3 way = Way(p.xy / 256);
    float3 over = Sky(way);
    float before = 0, away = 1;
    bool open = false, met = false;
    for (int i = 0; i < STEPS; i++) {
        float3 at = eye + way * away;
        bool inside = at.y < High(at.xz);
        if (inside && open) { met = true; break; }
        open = open || !inside;
        before = away;
        away += max(1.2, away * 0.06);
    }
    if (!met) return float4(over, 1000);
    for (int k = 0; k < 5; k++) {
        float middle = (before + away) / 2;
        float3 at = eye + way * middle;
        if (at.y < High(at.xz)) away = middle; else before = middle;
    }
    // the heights are of cells wider than these: what is seen there may be a little before it or behind
    static const float OFF[5] = {0, -1, 1, -2.2, 2.2};
    float3 at = eye + way * away;
    float4 found = 0;
    for (int n = 0; n < 5 && found.a < 0.9; n++)
        found += Kept(near_cells, near_first, near_metres, at + way * OFF[n] * near_metres) * (1 - found.a);
    for (int m = 0; m < 3 && found.a < 0.9; m++)
        found += Kept(far_cells, far_first, far_metres, at + way * OFF[m] * far_metres) * (1 - found.a);
    // nobody has seen it yet: a wall in the light of the sky
    float3 dim = SkyOver(sky, 0) * (way.y < 0 ? 0.4 : 0.34);
    float3 colour = found.rgb + dim * (1 - saturate(found.a));
    return float4(lerp(over, colour, exp(-away / 700)), away);
}
)";

const char* const kPut = R"(
Texture2D<float4> seen : register(t0);
SamplerState smooth_ : register(s0);

struct At {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};
At vs(uint id : SV_VertexID) {
    float2 t = float2((id << 1) & 2, id & 2);
    At o;
    o.pos = float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = t;
    return o;
}
float4 put(At i) : SV_Target {
    // the heights stand in steps, which paint is not clear enough to show
    float4 sum = 0;
    float weights = 0;
    for (int y = -2; y <= 2; y++) {
        for (int x = -2; x <= 2; x++) {
            float4 one = seen.SampleLevel(smooth_, i.uv + float2(x, y) * 1.1 / 256, 0);
            float weight = exp(-0.4 * (x * x + y * y));
            // lit signs and windows are brighter than a picture tells
            one.rgb *= lerp(0.9, 2, saturate(max(one.r, max(one.g, one.b)) * 1.3 - 0.2));
            sum += float4(one.rgb, one.a / (one.a + 20)) * weight;
            weights += weight;
        }
    }
    sum /= weights;
    return float4(sqrt(saturate(sum.rgb / 4)), sum.a);
}
)";

gpu::Picture* g_cells[2][2] = {};  // of each set, the one that holds what is known and the one to draw next
gpu::Picture* g_seen = nullptr;
gpu::Picture* g_above[2] = {};  // the sky, in the same way
Cells g_now[2] = {{.metres = kMetres[0]}, {.metres = kMetres[1]}};
bool g_filled = false;
uint32_t g_turn = 0, g_city = 0;
float g_sky[3] = {};
uint32_t g_data = 0;  // the picture's place in the console's memory while it holds ours, else 0
Vec3 g_eye{};

float Turned(double by) { return float(std::fmod(double(g_turn) * by, 1.0)); }

void Forget() {
    for (Cells& c : g_now) std::ranges::fill(c.first, -1e6f);
}

}  // namespace

namespace city_mirror {

bool Wanted() {
    return effects::g_city_mirror && effects::g_car_reflections && !ray_tracing::CarReflections() &&
           !menus::InFrontEnd() && !menus::InGarage();
}

void Send(const Camera& c) {
    Eye values{.view = view::Of(c)};
    std::ranges::copy(c.right, values.right);
    std::ranges::copy(c.up, values.up);
    std::ranges::copy(c.back, values.back);
    std::ranges::copy(c.place, values.place);
    d3d::Post(scene::kCityMirror, reinterpret_cast<const float*>(&values), kFloats);
}

void Take(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (count != kFloats || !picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    TakeConstants c{};
    std::memcpy(&c.eye, values, sizeof(c.eye));
    int32_t rect[4];
    if (!view::Fit(c.eye.view, *picture, rect)) return;
    gpu::Picture* ahead = context.ReadTarget(*depth);
    gpu::Picture* seen = context.CopyTarget(*picture);
    if (!ahead || !seen) return;
    wet_road::ReadSky(state, g_sky);
    if (!g_filled) Forget();
    c.turn[0] = Turned(0.7548776662), c.turn[1] = Turned(0.5698402910), c.turn[2] = Turned(0.3819660113);
    gpu::PassInfo pass{.hlsl = kTake.c_str(), .in = {ahead, seen}, .constants = &c, .bytes = sizeof(c)};
    for (gpu::Picture*& one : g_above)
        if (!view::Ensure(context, one, kSkySide, kSkySide, DXGI_FORMAT_R16G16B16A16_FLOAT)) return;
    c.before = g_now[g_turn & 1];
    pass.ps = "above";
    pass.in[2] = g_above[0];
    if (!context.RunPass(pass, *g_above[1])) return;
    std::swap(g_above[0], g_above[1]);
    // one set in each frame
    const uint32_t set = g_turn++ & 1;
    auto& [from, to] = g_cells[set];
    for (gpu::Picture** one : {&from, &to})
        if (!view::Ensure(context, *one, kWide * kColumns, kWide * kHigh / kColumns, DXGI_FORMAT_R16G16B16A16_FLOAT))
            return;
    c.before = g_now[set];
    c.now.metres = kMetres[set];
    for (int i = 0; i < 3; i++)
        c.now.first[i] = std::floor(c.eye.place[i] / kMetres[set]) - float(i == 1 ? kUnder[set] : kWide / 2);
    pass.ps = "take";
    pass.in[2] = from;
    if (!context.RunPass(pass, *to)) return;
    std::swap(from, to);
    g_now[set] = c.now;
    g_filled = true;
}

bool Draw(gpu::RenderContext& context, const gpu::State& state, const Vec3& eye) {
    g_data = 0;
    gpu::TargetBase* target = context.FindTarget(state.rt, false);
    if (!Wanted() || !target || !g_cells[0][0] || !g_cells[1][0] ||
        !view::Ensure(context, g_seen, kSide, kSide, DXGI_FORMAT_R16G16B16A16_FLOAT))
        return false;
    LookConstants c{.eye = {eye[0], eye[1], eye[2]}, .sky = {g_sky[0], g_sky[1], g_sky[2]}};
    uint32_t city = 0;
    gpu::Picture* heights = city_shape::Heights(context, c.land, city);
    if (!heights) return false;
    c.known = 1;
    // another city has other walls at the same places
    if (std::exchange(g_city, city) != city) Forget();
    c.near_ = g_now[0], c.far_ = g_now[1];
    if (!context.RunPass({.hlsl = kLook.c_str(),
                          .ps = "look",
                          .in = {heights, g_cells[0][0], g_cells[1][0], g_above[0]},
                          .constants = &c,
                          .bytes = sizeof(c)},
                         *g_seen) ||
        !context.RunPass({.hlsl = kPut, .ps = "put", .in = {g_seen}}, *target))
        return false;
    g_eye = eye;
    g_data = state.rt.data;
    return true;
}

int Stage(const gpu::State& state, bool small) {
    if (!g_data) return -1;
    for (int i = 0; i < 3; i++) {
        gpu::TextureDesc d;
        if (!gpu::DescribeStage(state, i, d) || d.format != kFormat) continue;
        if (mem::PhysicalFromVirtual(d.data) == g_data || (small && d.width == kSmallSide && d.height == kSmallSide))
            return i;
    }
    return -1;
}

void Tell(float values[4]) { std::ranges::copy(g_eye, values); }

void Reset() {
    for (auto& set : g_cells) set[0] = set[1] = nullptr;
    g_seen = g_above[0] = g_above[1] = nullptr;
    g_filled = false;
    g_data = 0;
}

}  // namespace city_mirror
