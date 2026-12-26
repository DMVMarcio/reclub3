// Clouds with volume. The console's sky is a painted dome around the city, whose clouds turn with it and are as flat from
// anywhere. Here a layer of air some hundred metres over the roofs holds the clouds, and for each pixel of the sky the
// way through it is followed: they drift with the wind, pass over each other as the car moves, and are lit by the moon
// or the low sun from above, by the city from below and by lightning from inside.
//
// Their colours stay those of the dome. It is read softened, so that its painted clouds are gone and its hours are not:
// where there are clouds that is what lies behind them and the light they are in.
//
// How dense the clouds are comes from a map made once, repeated over the land. All this is found at half the size of the
// picture, in sixteen ways in each 4 x 4 pixels, and evened out as it is laid on the sky.
#include "game/clouds.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "common/effects.h"
#include "game/lightning.h"
#include "game/view.h"
#include "game/weather.h"
#include "xdk/d3d8.h"

using namespace kernel;

namespace {

// what the game shines the glare of its sun or moon with
constexpr uint32_t kGlare = 0x50710C, kGlareYaw = 0x90, kGlarePitch = 0x94, kGlareStrength = 0x74;
constexpr uint32_t kConditions = 0x53F2E0, kHour = 0x4;
enum Hour { kDawn, kMidnight, kDusk };

constexpr float kCover[] = {0.36f, 0.66f, 0.96f};   // of the sky, clear, cloudy and in rain
constexpr float kSoften[] = {0.35f, 0.85f, 0.95f};  // how much of the painted clouds goes
constexpr float kBase[] = {900, 700, 480};          // metres up

constexpr uint32_t kMapSize = 512, kMapEdge = 2;  // texels, and those of the other side repeated around it
constexpr uint32_t kSmaller = 16;                 // times the picture's size, for the softened dome

struct Constants {
    view::View view;
    float right[3], seconds;
    float up[3], cover;
    float back[3], soften;
    float place[3], base;
    float moon[3], moonlight;  // towards it, and how strong
    float strike[3], flash;    // where lightning is, and how bright
    float glow[3], seed;       // of the city on the clouds; of the bolt
    float seen, own[3];        // of the bolt; the lightning's colour
};
constexpr uint32_t kFloats = sizeof(Constants) / sizeof(float);

// The map: how much of a cloud there is at a place, and how frayed it is. Both repeat without a seam
const char* const kMapHlsl = R"(
cbuffer B : register(b1) { float size; float edge; float2 unused; };
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}
float2 Random(int2 cell, int period, int turn) {
    uint2 u = uint2(((cell % period) + period) % period) + uint(turn) * 71;
    uint n = u.x * 1597334677u ^ u.y * 3812015801u;
    n = (n ^ (n >> 15)) * 2246822519u;
    n ^= n >> 13;
    return float2(n & 0xFFFF, n >> 16) / 65535;
}
float Slopes(float2 at, int period, int turn) {
    at *= period;
    int2 cell = int2(floor(at));
    float2 f = at - cell, w = f * f * f * (f * (f * 6 - 15) + 10);
    float corner[4];
    for (int i = 0; i < 4; i++) {
        int2 by = int2(i & 1, i >> 1);
        float angle = Random(cell + by, period, turn).x * 6.2831853;
        corner[i] = dot(float2(cos(angle), sin(angle)), f - by);
    }
    return lerp(lerp(corner[0], corner[1], w.x), lerp(corner[2], corner[3], w.x), w.y);
}
// 1 in the middle of a puff, 0 between them
float Puffs(float2 at, int period, int turn) {
    at *= period;
    int2 cell = int2(floor(at));
    float nearest = 2;
    for (int y = -1; y <= 1; y++) {
        for (int x = -1; x <= 1; x++) {
            float2 to = cell + int2(x, y) + Random(cell + int2(x, y), period, turn) - at;
            nearest = min(nearest, dot(to, to));
        }
    }
    return saturate(1 - sqrt(nearest));
}
float4 map(float4 p : SV_Position) : SV_Target {
    float2 at = (p.xy - edge) / size;
    float slopes = 0, puffs = 0, frayed = 0, share = 0.5;
    for (int i = 0; i < 6; i++, share *= 0.5) slopes += Slopes(at, 4 << i, i) * share;
    share = 0.55;
    for (int j = 0; j < 4; j++, share *= 0.5) puffs += Puffs(at, 7 << j, 10 + j) * share;
    share = 0.55;
    for (int k = 0; k < 4; k++, share *= 0.5) frayed += Puffs(at, 19 << k, 20 + k) * share;
    float shape = saturate(0.5 + slopes * 1.15);
    return float4(saturate(shape * 0.72 + puffs * 0.42 - 0.08), frayed, saturate(0.5 + slopes), 1);
}
)";

const char* const kHlsl = VIEW_HLSL(
    "float3 right_; float seconds; float3 over; float cover; float3 back; float soften; float3 place; float base; "
    "float3 moon; float moonlight; float3 strike; float flash; float3 glow; float seed; float seen; float3 own;") R"(
Texture2D<float4> map : register(t1);    // of `soft` and `spread`, the picture
Texture2D<float4> dome : register(t2);   // the console's sky, softened
Texture2D<float4> found : register(t3);
SamplerState smooth_ : register(s0);

static const float SIZE = 512, EDGE = 2;     // of the map, in texels
static const float THICK = 520;              // metres of air that holds clouds
static const float TILE = 5200, DETAIL = 1150;  // metres the map covers, and as its fine part
static const float FLOOR = 48;                // metres up in which the fine part changes
static const float2 WIND = float2(17, 7);    // metres a second
static const float DENSE = 0.011;            // of a metre's light a thick cloud stops
static const float FAR = 11000;              // metres away where they are gone into the haze
static const int STEPS = 14;

float3 World(float3 seen_) { return right_ * seen_.x + over * seen_.y + back * seen_.z; }
float3 Look(float2 at) { return normalize(World(float3((at - middle) / scale * float2(wide, high), -1))); }
bool IsSky(float2 at) { return depth.Load(int3(clamp(at, first, last), 0)).r <= 0; }
float2 Whole(float2 half_) { return clamp(floor(half_) * 2 + 0.5, first, last); }
float4 Map(float2 at) { return map.SampleLevel(smooth_, (frac(at) * SIZE + EDGE) / (SIZE + 2 * EDGE), 0); }
float2 DomeAt(float2 at) {
    float2 size;
    dome.GetDimensions(size.x, size.y);
    return at / 16 / size;
}
float Dither(float2 at) { return frac(52.9829189 * frac(dot(floor(at), float2(0.06711056, 0.00583715)))) - 0.5; }

// the picture where it shows the sky, sixteen times smaller
float4 soft(float4 p : SV_Position) : SV_Target {
    float4 sum = 0;
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            float2 at = floor(p.xy) * 16 + float2(x, y) * 4 + 2.5;
            if (all(at >= first) && all(at <= last) && IsSky(at)) sum += float4(map.Load(int3(at, 0)).rgb, 1);
        }
    }
    return sum / 16;
}

// and without its painted clouds
float4 spread(float4 p : SV_Position) : SV_Target {
    float4 sum = 0;
    int2 most = int2(last / 16);
    for (int y = -8; y <= 8; y++)
        for (int x = -12; x <= 12; x++)
            sum += map.Load(int3(clamp(int2(p.xy) + int2(x, y), int2(first / 16), most), 0)) *
                   exp(-(x * x / 50.0 + y * y / 18.0));
    return sum.a > 1e-4 ? float4(sum.rgb / sum.a, 1) : float4(glow, 0);
}

// how much of a cloud there is at a place: over 0 inside one. `up` is 0 at the bottom of the layer and 1 at its top
float Dense(float3 at, float up, bool fine) {
    float2 land = at.xz + WIND * seconds;
    float shape = Map(land / TILE).r * 0.62 + Map(land / (TILE * 2.7) + 0.37).r * 0.38;
    // the more sky is covered, the less it takes to be a cloud
    float body = saturate((shape - lerp(0.72, 0.22, cover)) / 0.24);
    float foot = 0.24 * (1 - body), head = foot + 0.18 + 0.62 * body;
    float dense = body * smoothstep(foot, foot + 0.14, up) * (1 - smoothstep(head - 0.28, head, up));
    if (fine && dense > 0) {
        // the fine part is another every so many metres up, and between two of them some of both
        float floor_ = at.y / FLOOR, part = frac(floor_);
        float2 fine_ = (land + WIND * seconds * 0.35) / DETAIL;
        float2 low = fine_ + frac(floor(floor_) * float2(0.7549, 0.5698));
        float2 high_ = fine_ + frac((floor(floor_) + 1) * float2(0.7549, 0.5698));
        float frayed = lerp(Map(low).g, Map(high_).g, part * part * (3 - 2 * part));
        dense = saturate((dense - (0.80 - frayed) * 0.85 * (1 - 0.55 * dense)) * 1.25);
    }
    return dense;
}

float4 march(float4 p : SV_Position) : SV_Target {
    float2 pixel = Whole(p.xy);
    if (!IsSky(pixel)) return float4(0, 0, 0, -1);
    float3 way = Look(pixel);
    // the earth is round: the layer comes down to the horizon some way off, not at the end of the world
    float rise = way.y + 0.045;
    if (rise <= 0.02 || way.y < -0.02) return float4(0, 0, 0, 1);
    float begin = base / rise, through = min(THICK / rise, 2600);
    float3 sky = dome.SampleLevel(smooth_, DomeAt(pixel), 0).rgb;
    float bright = max(sky.r, max(sky.g, sky.b));

    float3 light = 0;
    float left = 1, step = through / STEPS;
    // towards the moon light comes through the edges of a cloud, as a silver lining
    float facing = dot(way, moon);
    float lining = 0.35 + 1.9 * pow(saturate(facing), 6) + 5 * pow(saturate(facing), 60);
    for (int i = 0; i < STEPS && left > 0.03; i++) {
        float t = begin + step * (i + (Turn(p.xy) * 15 + Begin(p.xy)) / 16);
        float up = (t - begin) / through;
        float3 at = float3(place.x + way.x * t, base + up * THICK, place.z + way.z * t);
        float dense = Dense(at, up, true);
        if (dense <= 0) continue;
        // how much cloud is over it on the way to the moon
        float shade = Dense(at + moon * 70, up + moon.y * 70 / THICK, false) * 70 +
                      Dense(at + moon * 210, up + moon.y * 210 / THICK, false) * 160;
        float lit = exp(-shade * DENSE * 1.1), under = 1 - up;
        float3 sent = sky * (0.34 + 0.42 * up + 0.72 * lit);
        sent += lerp(sky, float3(0.62, 0.72, 0.95) * max(bright, 0.05), 0.5) * moonlight * lit * lining;
        sent += glow * under * under * (0.55 + 0.45 * exp(-dense * 2));
        float3 from = at - strike;
        sent += own * flash * (1.25 * exp(-dot(from, from) / (520.0 * 520.0)) + 0.30 * exp(-dot(from, from) / (2200.0 * 2200.0)));
        float stops = exp(-dense * DENSE * step);
        light += left * (1 - stops) * sent;
        left *= stops;
    }
    // far off they go into the colour of the sky
    float haze = 1 - exp(-pow(begin / (FAR * 0.55), 2));
    return float4(lerp(light, sky * (1 - left), haze), lerp(left, 1, haze * haze));
}

float Wave(float at, float turn) {
    float cell = floor(at), f = at - cell;
    float2 r = frac(sin(float2(cell, cell + 1) * 127.1 + turn * 311.7) * 43758.547);
    return lerp(r.x, r.y, f * f * (3 - 2 * f)) - 0.5;
}
float Path(float up, float turn) {
    float x = 0, most = 190, by = 1 / 210.0;
    for (int i = 0; i < 6; i++, most *= 0.52, by *= 2.1) x += Wave(up * by, turn + i * 3.1) * most;
    return x;
}
// the bolt in the plane that faces the camera, by metres across and up; `pixel` metres is one of the picture's
float Bolt(float across, float up, float pixel) {
    if (up > base * 1.02) return 0;
    float straight = 1.5 + pixel * 1.1, lit = 0;
    float main = abs(across - Path(up, seed));
    lit += straight / (main + straight * 0.35) * 0.30 + exp(-main / 45) * 0.12;
    for (int i = 0; i < 3; i++) {
        float from = base * (0.88 - 0.23 * i), down = from - up, length_ = 170 + 60 * i;
        if (down < 0 || down > length_) continue;
        float lean = (i & 1 ? -1 : 1) * (0.55 + 0.2 * i);
        float branch = abs(across - (Path(from, seed) + lean * down + Path(up, seed + 9 + i) - Path(from, seed + 9 + i)));
        lit += straight / (branch + straight * 0.5) * 0.16 * (1 - down / length_);
    }
    return lit * lit * 6;
}

float4 lay(float4 p : SV_Position) : SV_Target {
    if (!IsSky(p.xy)) return 0;
    float2 half_ = p.xy / 2 - 2;
    int2 corner = int2(floor(half_));
    float2 part = frac(half_);
    float4 sum = 0;
    float weights = 0;
    for (int y = 0; y < 5; y++) {
        for (int x = 0; x < 5; x++) {
            float4 there = found.Load(int3(max(corner + int2(x, y), 0), 0));
            if (there.a < 0 || any((corner + int2(x, y)) * 2 > last)) continue;
            float2 share = float2(x == 0 ? 1 - part.x : x == 4 ? part.x : 1, y == 0 ? 1 - part.y : y == 4 ? part.y : 1);
            sum += there * share.x * share.y;
            weights += share.x * share.y;
        }
    }
    float4 cloud = weights > 1e-3 ? sum / weights : float4(0, 0, 0, 1);
    float3 way = Look(p.xy);
    float3 sky = dome.SampleLevel(smooth_, DomeAt(p.xy), 0).rgb;
    float kept = 1 - soften * saturate(way.y * 8 + 0.4);
    float3 light = cloud.rgb + cloud.a * (1 - kept) * sky;
    [branch] if (flash > 0.01) {
        light += own * flash * 0.06;  // all of the air
        float2 to = strike.xz - place.xz;
        float away = length(to), flat_ = length(way.xz);
        to /= away;
        float ahead = dot(way.xz, to);
        [branch] if (seen > 0 && ahead > 0.2 * flat_) {
            float t = away / ahead;
            float across = (way.x * to.y - way.z * to.x) * t;
            light += own * flash * seen * min(Bolt(across, place.y + way.y * t, t * high / abs(scale.y)), 3);
        }
    }
    light += Dither(p.xy) / 255;
    return float4(max(light, 0), 1 - cloud.a * kept);
}
)";

gpu::Picture *g_map = nullptr, *g_soft = nullptr, *g_dome = nullptr, *g_found = nullptr;

bool MakeMap(gpu::RenderContext& context) {
    if (g_map) return true;
    uint32_t size = kMapSize + 2 * kMapEdge;
    if (!view::Ensure(context, g_map, size, size, DXGI_FORMAT_R16G16B16A16_FLOAT)) return false;
    float values[4] = {float(kMapSize), float(kMapEdge)};
    gpu::PassInfo pass{.hlsl = kMapHlsl, .ps = "map", .constants = values, .bytes = sizeof(values)};
    if (context.RunPass(pass, *g_map)) return true;
    context.ReleasePicture(g_map);
    g_map = nullptr;
    return false;
}

}  // namespace

namespace clouds {

bool Wanted() { return effects::g_clouds; }

void Send(const scene::Camera& c) {
    uint32_t conditions = R32(kConditions), glare = R32(kGlare);
    uint32_t hour = conditions ? R32(conditions + kHour) : kMidnight;
    float yaw = glare ? GF(glare + kGlareYaw) : 0, pitch = glare ? GF(glare + kGlarePitch) : 0;
    // one behind the horizon, or in the way of nothing, lights no cloud from above
    pitch = std::clamp(std::abs(pitch), 0.3f, 1.2f);
    const lightning::Strike& strike = lightning::Now();
    Constants values{.view = view::Of(c),
                     .right = {c.right[0], c.right[1], c.right[2]},
                     .seconds = std::fmod(weather::Seconds(), 7200.0f),
                     .up = {c.up[0], c.up[1], c.up[2]},
                     .cover = weather::Of(kCover),
                     .back = {c.back[0], c.back[1], c.back[2]},
                     .soften = weather::Of(kSoften),
                     .place = {c.place[0], c.place[1], c.place[2]},
                     .base = weather::Of(kBase),
                     .moon = {std::cos(pitch) * std::cos(yaw), std::sin(pitch), -std::cos(pitch) * std::sin(yaw)},
                     .moonlight = weather::Now() == weather::kRainy ? 0.15f
                                  : hour == kMidnight               ? 0.9f
                                                                    : 0.5f,
                     .strike = {strike.place[0], strike.place[1], strike.place[2]},
                     .flash = lightning::Wanted() ? strike.flash : 0,
                     .glow = {},
                     .seed = strike.seed,
                     .seen = strike.seen,
                     .own = {lightning::kColour[0], lightning::kColour[1], lightning::kColour[2]}};
    d3d::Post(scene::kClouds, reinterpret_cast<const float*>(&values), kFloats);
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (count != kFloats || !picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    uint32_t w = (picture->w + kSmaller - 1) / kSmaller, h = (picture->h + kSmaller - 1) / kSmaller;
    constexpr DXGI_FORMAT kLight = DXGI_FORMAT_R16G16B16A16_FLOAT;
    gpu::Picture* read = context.ReadTarget(*depth);
    gpu::Picture* own = read ? context.ReadTarget(*picture) : nullptr;
    if (!own || !MakeMap(context) || !view::Ensure(context, g_soft, w, h, kLight) ||
        !view::Ensure(context, g_dome, w, h, kLight) ||
        !view::Ensure(context, g_found, (picture->w + 1) / 2, (picture->h + 1) / 2, kLight))
        return;

    Constants c;
    std::memcpy(&c, values, sizeof(c));
    // the city's light on the clouds, in the colour the game gives its haze: the darker the hour, the more it is seen
    uint32_t haze = state.rs[gpu::kRsFogColor];
    float most = 0.02f;
    for (int i = 0; i < 3; i++) most = std::max(most, c.glow[i] = float(haze >> (16 - 8 * i) & 0xFF) / 255);
    for (float& g : c.glow) g *= std::pow(most, -0.55f) * 0.40f;

    int32_t rect[4];
    if (!view::Fit(c.view, *picture, rect)) return;
    gpu::PassInfo pass{.hlsl = kHlsl, .in = {read}, .constants = &c, .bytes = sizeof(c)};
    auto run = [&](const char* ps, gpu::Picture* second, gpu::Picture& out) {
        pass.ps = ps;
        pass.in[1] = second;
        return context.RunPass(pass, out);
    };
    if (!run("soft", own, *g_soft) || !run("spread", g_soft, *g_dome)) return;
    pass.in[2] = g_dome;
    if (!run("march", g_map, *g_found)) return;
    pass.in[3] = g_found;
    pass.ps = "lay";
    pass.blend = gpu::PassBlend::Over;
    std::copy(rect, rect + 4, pass.rect);
    context.RunPass(pass, *picture);
}

void Reset() { g_map = g_soft = g_dome = g_found = nullptr; }

}  // namespace clouds
