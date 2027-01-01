// The console's water is a flat sheet with two pictures: a small one of ripples, in seventeen steps, bends another of
// green water. Nothing is reflected in it. The sheet stays, and tells its colour and how much light falls there; the
// rest is painted over the picture twice in each view, after the ground and after glass, as the game draws water with
// both. Reflections come with those of the wet road.
//
// What lies under the sheet is kept before the first of it is drawn (`under`), and shows through where the water is
// shallow. At San Diego's beach the sheet ends in a straight line, a metre over the sand, and from there on a strip of
// the city's own goes up to it, with a picture of foam that comes and goes. That one is taken for water too, as far as
// the foam has come, and tells how much there is of both instead of the hue.
//
// Fences and glass go over water before that. So the sheet is drawn in one hue and one alpha, and where the picture no
// longer has both, something covers it.
#include "game/water.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <string_view>
#include <utility>

#include "common/effects.h"
#include "game/net_session.h"
#include "game/materials.h"
#include "game/picture_key.h"
#include "game/ray_blocks.h"
#include "game/ray_look_hlsl.h"
#include "game/sun_moon.h"
#include "game/surf_hlsl.h"
#include "game/view.h"
#include "game/waves_hlsl.h"
#include "game/weather.h"
#include "game/wet_road.h"
#include "gpu/simple_dirty.h"
#include "xdk/d3d8.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr float kMarked = -4100,
                kMarkedFoam = -4101;  // in the first register of the vertex programs, which the city does without
// In the picture's alpha, where the console has how wet the road is: hardly at all, for it adds its reflections by that
constexpr const char* kMark = "1.0 / 255";
constexpr const char* kFoamMark = "2.0 / 255";
// Water the console leaves in the dark is still to be told by its hue, so this much is added to all of it
constexpr const char* kLeast = "0.03";
// the pictures of the strips of foam at San Diego's beach, one after another, by picture_key.h
constexpr uint64_t kFoam[] = {
    0x01443a1b2195bc97, 0x08dcf1020e3609ee, 0x17e288c2b5a61197, 0x1aa1f0cedd1a8207, 0x1c56e88ebfb6f626,
    0x1fa19ebf03665fd7, 0x2920043154236316, 0x29c87d32e4eba40c, 0x2a0b4f454f45971f, 0x3139bd05d76be97a,
    0x4dd21f5b8330e547, 0x696439111f56edd1, 0x6a1d52b48c7e45ee, 0x7146d697938338de, 0x72e3db3f66dedf84,
    0x74aeb04fbc6e4c17, 0x79f9989ea2a02e58, 0x7c80fb6ec8e95807, 0x85bde61372bf676d, 0x9f4a3fd6190d0575,
    0xa9bcee0c382a7ddb, 0xae26e41cc6b6559e, 0xb0e934a77690f798, 0xbb1848664221c3ca, 0xd2a258007bda7f4d,
    0xdfa37c6f4097cd62, 0xee2fff7352b1fe46, 0xf91a6114f5d15fb2, 0xf9d7b5b8b3608b08, 0xff5a5d93e7d0844f,
};
constexpr uint32_t kAllColours = 0x01010101;  // D3DCOLORWRITEENABLE, as the chip has it

struct Constants {
    view::View view;
    float right[3], seconds;  // the camera's axes and place in the world
    float over[3], sea;
    float back[3], shines;  // how bright the sun or the moon is
    float place[3], own;    // 1 where no reflections of wet_road.cpp follow; the renderer's to set
    float way[3], unused1;  // towards the sun or the moon, in the world
    float colour[3], unused2;
    float sky[3], unused3;  // over the roofs; the renderer's to set
};
constexpr uint32_t kFloats = sizeof(Constants) / sizeof(float);

const char* const kHlsl = VIEW_HLSL(
    "float3 right_; float seconds; float3 over; float sea; float3 back; float shines; float3 place; float own;"
    "float3 way; float un1; float3 colour; float un2; float3 sky; float un3;") SKY_OVER_HLSL WAVES_HLSL R"(
Texture2D<float4> scene : register(t1);
Texture2D<float4> kept : register(t2);  // what `keep` made: the game's own colour there, and metres ahead

static const float LEAST = 0.03;  // kLeast

// what was there before the water: its colour, and metres ahead
Texture2D<float4> below : register(t3);

bool IsWater(float2 at) { return kept.Load(int3(at, 0)).a > 0; }
)" OPEN_WATER_HLSL R"(

float3 World(float3 seen) { return right_ * seen.x + over * seen.y + back * seen.z; }
float3 Eyes(float3 world) { return float3(dot(world, right_), dot(world, over), dot(world, back)); }

float Random(int2 cell) {
    uint n = uint(cell.x) * 1597334677u ^ uint(cell.y) * 3812015801u;
    n = (n ^ (n >> 15)) * 2246822519u;
    return float((n ^ (n >> 13)) & 0xFFFFFF) / 16777215;
}
float Noise(float2 p) {
    float2 cell = floor(p), f = p - cell;
    f = f * f * (3 - 2 * f);
    int2 c = int2(cell);
    return lerp(lerp(Random(c), Random(c + int2(1, 0)), f.x), lerp(Random(c + int2(0, 1)), Random(c + 1), f.x), f.y);
}

float4 under(float4 p : SV_Position) : SV_Target {
    return float4(scene.Load(int3(p.xy, 0)).rgb, min(Ahead(p.xy), 60000));
}

// metres of water straight down to what was there before it, from a place of its surface `away` metres ahead
float Deep(float2 p, float away) {
    float down = -World(Place(p)).y * (below.Load(int3(p, 0)).a / away - 1);
    // depth is coarse far off
    return max(down, 0) + 4 * smoothstep(120, 300, away);
}
// what is only wet does not mirror yet, and the sheet has no edge
float Surface(float deep) { return smoothstep(0, 0.10, deep); }

// how much of the water has come to a place of the beach `deep` metres under it. Out in the sea it is all there
float Comes(float4 seen, float deep) { return smoothstep(0.5, 0.75, max(seen.b, smoothstep(0.35, 0.8, deep))); }

// which water the picture has at a pixel: 0 for none, 1 for a sheet of it, 2 for a beach's
int Marked(float4 seen) {
    if (seen.g < LEAST - 1.5 / 255) return 0;
    if (abs(seen.a * 255 - 2) < 0.4) return 2;
    return abs(seen.a * 255 - 1) < 0.4 && all(abs(seen.rb - seen.g * float2(0.5, 1)) < 2.6 / 255) ? 1 : 0;
}

// how much of the open sea the air before it hides, all of it at the horizon, however low the camera is
float Air(float2 p) {
    static const float FAR = 450, LOW = 0.014;  // metres that hide most, and the slope down from the horizon
    if (sea != 1) return 0;
    float pixel;
    float3 to = World(Place(p));
    float reach = length(OnSea(place, place + to, wide / scale.x, sea, pixel) - place.xz);
    return 1 - exp(-pow(reach / FAR, 1.5)) * (1 - exp(-pow(max(-normalize(to).y, 0) / LOW, 1.5)));
}

// How much of a surface there is, how bright the console has it, on a beach 1 and how much foam, and metres ahead. The
// first is below 0 for sand that the water has not come to, which is lit as any other
float4 keep(float4 p : SV_Position) : SV_Target {
    float4 seen = scene.Load(int3(p.xy, 0));
    int what = Marked(seen);
    // where the two meet, or something else, a pixel may have some of both: it goes by one beside it
    bool mixed = what != 1 && abs(seen.a * 255 - 1.5) < 1;
    [branch] if (mixed) {
        static const float2 BESIDE[] = {float2(0, 1), float2(0, -1), float2(1, 0), float2(-1, 0)};
        for (int i = 0; i < 4; i++) {
            float4 other = scene.Load(int3(p.xy + BESIDE[i], 0));
            int its = Marked(other);
            [flatten] if (its == 1 && what != 1 || its == 2 && what == 0) {
                what = its;
                seen = other;
            }
        }
    }
    if (what == 0) return 0;
    // far away the depth is too coarse for a direction, and the hue tells enough: the sea goes on to the horizon. Nor does
    // the step between the two tell one, where it is lower than a pixel
    float away = Ahead(p.xy);
    if (what == 1 && !mixed && away < 25 && World(Normal(p.xy, Place(p.xy))).y < 0.9) return 0;
    float deep = Deep(p.xy, away), foam = what == 2 ? seen.r : 0, comes = what == 2 ? Comes(seen, deep) : 1;
    return float4(comes <= 0 ? -1 : Surface(deep * comes) * comes * (1 - 0.8 * foam) * (1 - Air(p.xy)), max(seen.g - LEAST, 0), what == 2 ? 1 + foam : 0,
                  away);
}

// how near a shore or a wall is, 0 to 1 beside it
float Shore(float3 at, float3 world, float pixel) {
    float near = 0;
    [branch] if (pixel >= 0.5) return 0;  // too far for foam to be seen
    [loop] for (int i = 0; i < 16; i++) {
        float2 turned;
        sincos(i * 2.4, turned.y, turned.x);
        float far = 0.15 + 2.4 * (i + 0.5) / 16;
        float3 to = at + Eyes(float3(turned.x, 0, turned.y) * far);
        if (to.z > -0.5) continue;
        float2 pixel_there = Pixel(to);
        if (any(pixel_there < first) || any(pixel_there > last) || kept.Load(int3(pixel_there, 0)).a > 0) continue;
        float3 there = place + World(Place(pixel_there)) - world;
        if (abs(there.y) < 0.02 || abs(there.y) > 0.9 || length(there.xz) > 3) continue;
        // as far as where its plane comes out of the water, as what each try finds differs by steps
        float3 faces = World(Normal(pixel_there, Place(pixel_there)));
        float across = length(faces.xz);
        if (across < 0.2) continue;
        near = max(near, 1 - clamp(abs(dot(faces, there)) / across, 0, length(there.xz)) / 2.8);
    }
    return near * saturate(2 - 4 * pixel);
}

float4 paint(float4 p : SV_Position) : SV_Target {
    float4 water = kept.Load(int3(p.xy, 0));
    if (water.a <= 0) discard;
    water.r = max(water.r, 0);
    float3 at = Place(p.xy), world = place + World(at), eye = normalize(World(at));
    float pixel;
    float2 flat_ = OnSea(place, world, wide / scale.x, sea, pixel);
    Waves w = WavesAt(flat_, seconds, pixel, sea);
    float3 normal = normalize(float3(-w.slope.x, 1, -w.slope.y));
    float faces = saturate(dot(-eye, normal));

    // light goes into it and comes back coloured, more through the thin crests
    float level = 0.75 * pow(water.g, 0.75);  // the console's light goes by the corners of a coarse mesh
    float3 body = level * lerp(float3(0.80, 1.00, 0.97), float3(0.42, 0.98, 1.24), sea);
    body = max(body, 0) * (0.30 + lerp(0.30, 0.45, sea) * saturate(w.height * 2.6 - 0.2) + 1.6 * saturate(dot(w.slope, eye.xz) + 0.04));

    float shore = water.b > 0 ? 0 : Shore(at, world, pixel);
    [branch] if (shore > 0) {
        // it laps: lines of foam that come in and leave
        float2 drift = world.xz + 0.12 * seconds * float2(0.7, 0.4);
        float bits = 0.55 * Noise(drift / 0.33) + 0.3 * Noise(drift / 0.12 + 9) + 0.15 * Noise(drift / 0.05);
        float comes = 0.5 + 0.5 * sin(seconds * 0.8 + 3 * Noise(world.xz / 5));
        float line_ = exp(-pow((shore - 0.62 - 0.28 * comes) / 0.12, 2)) + 0.8 * smoothstep(0.75, 1, shore);
        float foam = smoothstep(0.42, 0.80, bits + 0.22 * line_ - 0.12) * saturate(line_ + 0.3 * shore);
        body = lerp(body, (level + 0.05) * 2.1, foam * lerp(0.24, 0.85, sea));
    }

    // the bottom shows through, moved by the waves
    float deep = Deep(p.xy, water.a);
    float sand = sea == 1 ? 0.74 : 1;  // wet sand is dark, under the sea too
    [branch] if (water.b > 0) {
        float come = scene.Load(int3(p.xy, 0)).b, comes = Comes(float4(0, 0, come, 0), deep);
        deep *= comes;
        sand = 1 - 0.26 * saturate(come / 0.45);
    }
    float2 moved = clamp(p.xy + w.slope * min(deep, 1) * 0.35 / pixel, first, last);
    float4 bottom = below.Load(int3(moved, 0));
    if (bottom.a < water.a || kept.Load(int3(moved, 0)).a <= 0) bottom = below.Load(int3(p.xy, 0));
    float3 passes = exp(-deep * 1.4 * lerp(float3(2.0, 1.2, 1.4), float3(1.7, 0.75, 0.65), sea));
    body = lerp(body, bottom.rgb * sand, passes);
    float3 tint = lerp(1, sky / max(max(sky.r, max(sky.g, sky.b)), 0.01), 0.25);
    body = lerp(body, (level + 0.03) * 2.3 * tint, saturate(water.b - 1));

    [branch] if (own > 0) {
        float mirror = OpenMirror(max(faces, 0.04 + 0.5 * sqrt(w.lost))), metres;
        float3 ray = reflect(eye, normalize(lerp(float3(0, 1, 0), normal, 0.5)));
        ray.y = max(ray.y, 0.03);
        body = lerp(body, FarLook(p.xy, at, normalize(Eyes(ray)), Eyes(float3(0, 1, 0)), sky, metres), mirror * 0.9 * water.r);
    }

    // the path of the sun or the moon
    float3 half_way = normalize(way - eye);
    float rough = 0.0012 + 0.9 * w.lost, along = saturate(dot(normal, half_way));
    float spread = along * along * (rough - 1) + 1;
    float glint = rough / (3.1416 * spread * spread);
    body += colour * shines * min(glint * 0.05, 1.6) * smoothstep(-0.02, 0.05, way.y) * water.r;

    return float4(body, 0);  // for the console, no wet road
}

// The air over the open sea: far water and the foot of the sky go over into one colour, the sky's there, and no line
// parts them
float4 haze(float4 p : SV_Position) : SV_Target {
    static const float LOW = 0.022;  // the slope up to which it reaches
    float3 way_ = normalize(World(Place(p.xy)));
    float4 water = kept.Load(int3(p.xy, 0));
    float ahead = Ahead(p.xy), amount;
    [branch] if (water.a > 0 && water.b == 0 && abs(ahead / water.a - 1) < 0.02) {
        amount = Air(p.xy);
    } else {
        if (!Empty(p.xy) || way_.y > 2.3 * LOW) discard;
        amount = exp(-pow(max(way_.y, 0) / LOW, 1.5));
    }
    if (amount < 0.03) discard;

    // the sky over the sea's end, past clouds, buoys and stars
    float3 level_ = normalize(float3(way_.x, 0, way_.z)), side = float3(-level_.z, 0, level_.x), up = Eyes(float3(0, 1, 0));
    float4 sum = float4(sky, 1) * 0.3;  // all there is when the picture ends below the horizon
    float over_sea = 0;
    [loop] for (int i = -2; i <= 2; i++) {
        // never at the same places twice, or a mast or a far lamp would draw a line
        float by = Random(int2(p.xy) * 7 + i);
        float3 there = level_ + side * (i + by - 0.5) * 0.031;
        float2 foot = Pixel(Eyes(there - float3(0, 0.008, 0)) * 1e4);
        if (all(foot >= first) && all(foot <= last) && kept.Load(int3(foot, 0)).a > 0) over_sea++;
        for (int j = 0; j < 2; j++) {
            float2 at = Pixel(Eyes(there + float3(0, 0.012 + 0.021 * (j + frac(by * 61)), 0)) * 1e4);
            at.y = max(at.y, first.y);  // the sky may be just over the picture
            if (any(at < first) || any(at > last) || !Empty(at)) continue;
            sum += float4(min(scene.Load(int3(at, 0)).rgb, scene.Load(int3(min(at + float2(4, 0), last), 0)).rgb), 1);
        }
    }
    if (water.a <= 0) amount *= over_sea / 5;  // no haze over land
    amount += (Random(int2(p.xy)) - 0.5) / 128;
    return float4(sum.rgb / sum.a, saturate(amount));
}
)";

bool g_drawing = false;  // the game's water, on the game's thread
bool g_changed = false;
std::array<std::array<float, 4>, 4> g_kept_registers;
uint32_t g_kept_writes, g_kept_blend;
bool g_any = false;    // some was drawn since the last Send
bool g_hazy = false;   // the sea was painted, and its haze was not
bool g_begun = false;  // what is under it was kept since the last Send
scene::Camera g_eye;   // as of Begin

Constants g_sea{};                // what it was last painted with, its view not fitted yet
gpu::Picture* g_water = nullptr;  // `keep`
gpu::Picture* g_under = nullptr;

bool IsFoam(const gpu::State& state) {
    return state.textures[0] && !state.textures[1] && state.simple[gpu::kMBlendEnable / 4] &&
           state.simple[gpu::kMZWriteEnable / 4] && std::ranges::binary_search(kFoam, picture_key::Of(state, 0));
}

// what it was before
uint32_t SetSimple(gpu::State& state, uint32_t method, uint32_t value) {
    gpu::MarkSimple(method / 4);
    return std::exchange(state.simple[method / 4], value);
}

bool Put(std::string& in, std::string_view what, std::string_view by) {
    const size_t at = in.rfind(what);
    if (at == std::string::npos) return false;
    in.replace(at, what.size(), by);
    return true;
}

}  // namespace

// draws a sheet of water, by the class of `water.shadert`: thiscall(mesh and how much of it)
X86_EXTERN_FUNC(__imp__sub_00359130);
X86_FUNC(sub_00359130) {
    g_drawing = water::Wanted();
    __imp__sub_00359130(ctx, base);
    g_drawing = false;
}

namespace water {

bool Wanted() { return effects::g_water; }
bool Any() { return g_any; }
float Seconds() { return Wanted() ? weather::Seconds() + 1 : 0; }
float Sea() {
    constexpr uint32_t kSanDiego = 0, kDetroit = 2;  // the sea and a river; Tokyo's are canals
    const uint32_t config = R32(net_session::kGameConfig);
    const uint32_t city = config ? R32(config + net_session::kCity) : kSanDiego;
    return city == kSanDiego ? 1.0f : city == kDetroit ? 0.6f : 0.0f;
}

void BeforeDraw(gpu::State& state) {
    g_changed = false;
    // as the game has it, clear water is no wall for a ray
    if (ray_blocks::Teaching()) return;
    const bool foam = Wanted() && IsFoam(state);
    g_changed = foam || (g_drawing && state.textures[0] && state.textures[1]);
    if (!g_changed) return;
    if (!std::exchange(g_begun, true)) scene::BeforeWater();
    g_any = true;
    std::copy_n(state.vsc.begin(), g_kept_registers.size(), g_kept_registers.begin());
    state.vsc[0] = {foam ? kMarkedFoam : kMarked, g_eye.right[1], g_eye.up[1], g_eye.back[1]};
    if (foam) {
        state.vsc[1] = {g_eye.right[0], g_eye.up[0], g_eye.back[0], g_eye.place[0]};
        state.vsc[2] = {g_eye.right[2], g_eye.up[2], g_eye.back[2], g_eye.place[2]};
        state.vsc[3] = {Seconds()};
    }
    // the picture's alpha, which the console keeps for wet roads, tells where it is until `keep` is done
    g_kept_blend = SetSimple(state, gpu::kMBlendEnable, 0);
    g_kept_writes = SetSimple(state, gpu::kMColorWriteEnable, kAllColours);
}

void AfterDraw(gpu::State& state) {
    if (!std::exchange(g_changed, false)) return;
    std::ranges::copy(g_kept_registers, state.vsc.begin());
    SetSimple(state, gpu::kMBlendEnable, g_kept_blend);
    SetSimple(state, gpu::kMColorWriteEnable, g_kept_writes);
}

void Begin(const scene::Camera& c) {
    g_eye = c;
    const view::View values = view::Of(c);
    d3d::Post(scene::kUnderWater, reinterpret_cast<const float*>(&values), sizeof(values) / sizeof(float));
}

void Send(const scene::Camera& c) {
    g_any = g_begun = false;
    const sun_moon::Body body = sun_moon::Now();
    Constants values{
        .view = view::Of(c),
        .seconds = Seconds(),
        .sea = Sea(),
        .shines = body.light * (body.moon ? 0.6f : 1.0f),
    };
    std::ranges::copy(c.right, values.right);
    std::ranges::copy(c.up, values.over);
    std::ranges::copy(c.back, values.back);
    std::ranges::copy(c.place, values.place);
    std::ranges::copy(body.lights, values.way);
    std::ranges::copy(body.colour, values.colour);
    d3d::Post(scene::kWater, reinterpret_cast<const float*>(&values), kFloats);
    g_hazy = values.sea == 1;
}

bool Hazy() { return g_hazy; }

void SendHaze() {
    g_hazy = false;
    d3d::Post(scene::kSeaHaze);
}

bool IsSurf(const gpu::State& state) { return Variant(state) == kFoamVariant || IsFoam(state); }

uint32_t Variant(const gpu::State& state) {
    return state.vsc[0][0] == kMarked ? kVariant : state.vsc[0][0] == kMarkedFoam ? kFoamVariant : 0;
}

std::string Vertex(std::string hlsl) {
    Put(hlsl, "    o.tc2 = oT2;\n", "    o.tc2 = float4(vp, 1);\n");
    return hlsl;
}

std::string Pixel(std::string hlsl, uint32_t variant) {
    Put(hlsl, "alphatest(outc.a);", "");
    // the sea's end stands over the horizon, like a wall before the sky
    Put(hlsl, "float4 tc0 = i.tc0", "if (dot(i.tc2.xyz, c[0].yzw) > 0) discard;\n    float4 tc0 = i.tc0");
    if (variant == kFoamVariant) {
        // Its own pictures, 30 that take turns, are not used: its place on the strip, the sea at the foot, is enough for
        // waves that move with every frame. The light is as the water beside it has it
        hlsl.insert(0, WAVES_HLSL SURF_HLSL);
        Put(hlsl, "return outc;",
            R"(float3 seen = i.tc2.xyz;
float2 from = float2(dot(c[1].xyz, seen), dot(c[2].xyz, seen)), world = from + float2(c[1].w, c[2].w);
float2 by_x = ddx(from), by_y = ddy(from);  // finer than the world's, whose numbers are large
float shore = 1 - tc0.y, shore_x = ddx(shore), shore_y = ddy(shore), area = by_x.x * by_y.y - by_x.y * by_y.x;
float2 up = float2(shore_x * by_y.y - shore_y * by_x.y, shore_y * by_x.x - shore_x * by_y.x) / (abs(area) > 1e-9 ? area : 1e-9);
float wide = 9;  // as the beach's pieces have it, 7 to 11
Surf surf = SurfAt(world, float2(up.x < 0 ? -1 : 1, 0), shore * wide, wide, c[3].x, sqrt(abs(area)));  // it lies along z
return float4(surf.foam, )" +
                std::string(kLeast) +
                " + 0.3 * dot(v0.rgb, float3(0.3, 0.59, 0.11)), surf.water > 0 ? 0.5 + 0.5 * surf.water : 0.45 * "
                "surf.wet, " +
                kFoamMark + ");");
        return hlsl;
    }
    // how bright the second picture is, all of it together, in the light that the game gives the place
    Put(hlsl, "return outc;",
        R"(outc = 0;
for (int one = 0; one < 9; one++) outc.rgb += tex1.SampleLevel(smp1, float2(one % 3, one / 3) / 3.0, 3).rgb / 9;
return float4(float3(0.5, 1, 1) * ()" +
            std::string(kLeast) + " + dot(outc.rgb * v0.rgb, float3(0.3, 0.59, 0.11))), " + kMark + ");");
    return hlsl;
}

void DrawUnder(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    Constants c{};
    if (count != sizeof(c.view) / sizeof(float) || !picture || !depth || picture->w != depth->w ||
        picture->h != depth->h)
        return;
    std::memcpy(&c.view, values, sizeof(c.view));
    gpu::Picture* ahead = context.ReadTarget(*depth);
    gpu::Picture* seen = context.ReadTarget(*picture);
    if (!ahead || !seen || !view::Ensure(context, g_under, picture->w, picture->h, DXGI_FORMAT_R16G16B16A16_FLOAT))
        return;
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "under", .in = {ahead, seen}, .constants = &c, .bytes = sizeof(c)};
    if (view::Fit(c.view, *picture, pass.rect)) context.RunPass(pass, *g_under);
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (count != kFloats || !picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    Constants c{};
    std::memcpy(&c, values, sizeof(c));
    gpu::Picture* ahead = context.ReadTarget(*depth);
    gpu::Picture* seen = context.CopyTarget(*picture);
    if (!ahead || !seen || !g_under || g_under->w != picture->w || g_under->h != picture->h ||
        !view::Ensure(context, g_water, picture->w, picture->h, DXGI_FORMAT_R16G16B16A16_FLOAT))
        return;
    wet_road::ReadSky(state, c.sky);
    g_sea = c;
    gpu::PassInfo pass{
        .hlsl = kHlsl, .ps = "keep", .in = {ahead, seen, nullptr, g_under}, .constants = &c, .bytes = sizeof(c)};
    if (!view::Fit(c.view, *picture, pass.rect) || !context.RunPass(pass, *g_water)) return;
    c.own = wet_road::AddWater(context, *g_water) ? 0.0f : 1.0f;
    materials::AddWater(context, *ahead, *g_water);
    pass.ps = "paint";
    pass.in[2] = g_water;
    context.RunPass(pass, *picture);
}

void DrawHaze(gpu::RenderContext& context, const gpu::State& state) {
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (!picture || !depth || !g_water || g_water->w != picture->w || g_water->h != picture->h ||
        depth->w != picture->w || depth->h != picture->h)
        return;
    gpu::Picture* ahead = context.ReadTarget(*depth);
    gpu::Picture* seen = context.CopyTarget(*picture);
    if (!ahead || !seen) return;
    Constants c = g_sea;
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "haze", .in = {ahead, seen, g_water}, .constants = &c, .bytes = sizeof(c)};
    pass.blend = gpu::PassBlend::Alpha;
    if (view::Fit(c.view, *picture, pass.rect)) context.RunPass(pass, *picture);
}

void Reset() { g_water = g_under = nullptr; }

}  // namespace water
