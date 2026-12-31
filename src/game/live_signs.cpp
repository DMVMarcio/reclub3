// The console paints its signs as if lit, and none is any brighter than a white wall. Here what is neon in the picture of
// a sign, or a box with lamps in it, shines past white, so that the glow of the finished picture takes it, and each sign
// is a light among those of lamps: it falls on the street, walls, cars, smoke and rain in the sign's own colour.
//
// A sheet of 128 pixels has three signs or so, and one draw of the game has all those of a block that share a sheet.
// Where each stands is read from the vertices as they are drawn. A few of them, always the same ones, blink or fail.
#include "game/live_signs.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <string_view>
#include <unordered_map>
#include <utility>

#include "common/effects.h"
#include "game/menus.h"
#include "game/ray_mesh.h"
#include "game/weather.h"
#include "gpu/shaders.h"
#include "gpu/texture.h"
#include "kernel/kernel.h"

using namespace scene;
using light_sources::Light;

namespace {

constexpr size_t kMark = 0;        // the first of the registers of the vertex programs, which these draws have none of
constexpr size_t kFaults = 4;      // two for each sign that fails
constexpr size_t kMostFaults = 6;  // in one draw
constexpr size_t kView = 2, kWorld = 256;  // D3DTS_VIEW, D3DTS_WORLD
constexpr float kMarked = -4098;           // window_rooms.cpp has -4096 and worn_road.cpp -4097
constexpr uint32_t kCityMade = 0x50715C;   // anew by each load

const char* const kHlsl = R"(
// How bright the sign is at a place, 0 to 1: those that fail are told by where they are, as the whole block is one draw
float Working(float3 world, int part) {
    for (int i = 4; i < 16 && c[i].w >= 0; i += 2) {
        float along = dot(world - c[i].xyz, c[i + 1].xyz);
        int told = int(c[i + 1].w + 0.5), half_of = told / 8;
        if (told % 8 != part || abs(along) > 1.02 || distance(world, c[i].xyz) > 14) continue;
        return half_of == 0 || along * (half_of == 1 ? 1 : -1) > 0.25 ? c[i].w : 1;
    }
    return 1;
}
float4 Shining(float4 drawn, float3 own, float2 uv, float3 seen, float clear) {
    float2 in_sheet = frac(uv);
    // a sheet lies upside down: its upper half is the one past 0.5
    int part = c[0].y == 0 ? (in_sheet.y > 0.5 ? 0 : in_sheet.x > 0.5 ? 2 : 1) : c[0].y == 1 ? min(int(in_sheet.x * 3), 2) : 0;
    bool neon = int(c[0].z) >> part & 1, box = int(c[0].w) >> part & 1;
    if (!neon && !box) return drawn;
    float3 from = seen - float3(c[1].w, c[2].w, c[3].w);
    float works = Working(float3(dot(c[1].xyz, from), dot(c[2].xyz, from), dot(c[3].xyz, from)), part);
    // the tubes are what is bright in the picture, and the rest is what they light
    float top = max(own.r, max(own.g, own.b));
    float tube = neon ? smoothstep(0.35, 0.85, top) : smoothstep(0.25, 0.9, top);
    float3 light = own * own * tube * (neon ? 1.7 : 0.5) * works * clear;
    return float4(drawn.rgb * lerp(1, lerp(neon ? 0.55 : 0.4, 0.25, tube), 1 - works) + light, drawn.a);
}
)";

// How a sheet is divided: one sign over two, three beside each other, or a sheet that is one sign
enum Layout : uint8_t { kThree, kColumns, kWhole };
enum What : uint8_t { kPainted, kNeon, kBox };
struct Part {
    What what = kPainted;
    uint32_t colour = 0;
};
struct Known {
    uint64_t key;
    Layout layout;
    Part parts[3];
};
constexpr Known kKnown[] = {
#include "game/live_signs.inc"
};

// of a sheet, from its corner nearest to 0
struct Box {
    float u, v, wide, high;
};
constexpr Box kBoxes[][3] = {
    {{0, 0.5f, 1, 0.5f}, {0, 0, 0.5f, 0.5f}, {0.5f, 0, 0.5f, 0.5f}},
    {{0, 0, 1 / 3.0f, 1}, {1 / 3.0f, 0, 1 / 3.0f, 1}, {2 / 3.0f, 0, 1 / 3.0f, 1}},
    {{0, 0, 1, 1}, {0, 0, 1, 1}, {0, 0, 1, 1}},
};

// What is wrong with a sign. kHalf: some of its tubes are dead
enum Fault : uint8_t { kNone, kStutters, kBlinks, kHalf, kDying };
struct Sign {
    Vec3 middle, faces, along;  // along: to its side, one over half of its width long
    Vec3 colour;
    float size;  // metres
    uint8_t part;
    bool neon, two_sided;
    Fault fault;
    uint32_t seed;
};
struct Block {
    std::vector<Sign> signs;
    uint64_t turned;  // the matrix they were read with: those of petrol stations go round
    float seen;       // Seconds
};

std::mutex g_lock;  // of what the render thread reads from the draws
std::unordered_map<uint64_t, Block> g_blocks;
uint32_t g_city = 0;

// on the game's thread. The game loads others in the place of those left behind
std::map<std::pair<uint32_t, uint64_t>, const Known*> g_found;  // by address and the first pixels
bool g_changed = false;
std::array<std::array<float, 4>, 4> g_kept;

// on the render thread, by the draw under way
bool g_drawing = false;
std::array<std::array<float, 4>, kMostFaults * 2> g_failing;

constexpr float kKept = 40;  // seconds a block is remembered that is not seen
constexpr float kFar = 80;   // metres, of a light
constexpr float kFadeFrom = 50;
constexpr size_t kMostLights = 16;

float Length(const Vec3& v) { return std::sqrt(Dot(v, v)); }
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

float Random(uint32_t seed, int32_t step) {
    uint32_t n = seed * 1597334677u ^ uint32_t(step) * 3812015801u;
    n = (n ^ (n >> 15)) * 2246822519u;
    return float((n ^ (n >> 13)) & 0xFFFFFF) / 16777215;
}

Fault FaultOf(uint32_t seed, bool neon) {
    const float luck = Random(seed, 1);
    if (!neon) return luck < 0.04f ? kStutters : kNone;
    return luck < 0.06f ? kStutters : luck < 0.11f ? kBlinks : luck < 0.14f ? kHalf : luck < 0.16f ? kDying : kNone;
}

// from 0, out, to 1
float Working(const Sign& s, float now) {
    now += 60 * Random(s.seed, 2);
    const float own = Random(s.seed, 3);
    const auto quick = [&](float each) { return Random(s.seed, int32_t(now / each) + 16); };
    switch (s.fault) {
        case kStutters: {
            const float cycle = 4 + 5 * own, at = now / cycle, inside = (at - std::floor(at)) * cycle;
            return inside < 0.5f + Random(s.seed, int32_t(at) + 64) && quick(0.055f) < 0.5f ? 0.12f : 1;
        }
        case kBlinks: {
            const float cycle = 1.4f + 1.2f * own, at = now / cycle, inside = (at - std::floor(at)) * cycle;
            return std::clamp(std::min(inside / 0.05f, (0.62f * cycle - inside) / 0.12f), 0.0f, 1.0f);
        }
        case kHalf:
            return quick(0.07f) > 0.985f ? 0.5f : 0.03f;
        case kDying:
            return quick(1.1f) > 0.62f && quick(0.06f) > 0.45f ? 0.8f : 0.05f;
        default:
            return 1;
    }
}

const Known* Find(const gpu::State& state) {
    gpu::TextureDesc d;
    if (!gpu::DescribeStage(state, 0, d) || d.cube) return nullptr;
    const void* pixels = kernel::HostPtr(d.data);
    const uint32_t size = gpu::LevelSize(d, 0);
    const std::pair place{d.data, gpu::Hash(pixels, std::min(size, 256u))};
    if (auto at = g_found.find(place); at != g_found.end()) return at->second;
    const uint32_t shape[] = {d.format, d.width, d.height};
    const uint64_t key = gpu::Hash(pixels, size, gpu::Hash(shape, sizeof(shape)));
    const Known* known = std::ranges::find(kKnown, key, &Known::key);
    if (g_found.size() > 4096) g_found.clear();
    return g_found[place] = known != std::end(kKnown) ? known : nullptr;
}

// the city is drawn without vertex programs
bool CanBe(const gpu::State& s) {
    return s.textures[0] && !s.textures[2] && !s.textures[3] && !(s.vs && !s.vs->program.empty()) &&
           s.rs[gpu::kRsZEnable];
}

bool Marked(const gpu::State& s) { return s.vsc[kMark][0] == kMarked && CanBe(s); }

Vec3 Colour(uint32_t rgb) {
    Vec3 out;
    for (int i = 0; i < 3; i++) out[size_t(i)] = std::pow(float(rgb >> (16 - 8 * i) & 255) / 255, 1.6f);
    return out;
}

// The signs in a mesh. How a triangle's picture lies tells where the middle of the whole sign is, and so which
// triangles are of one
std::vector<Sign> Read(const gpu::State& state, const gpu::Assembled& a, const Known& known) {
    static ray_mesh::Mesh mesh;
    std::vector<Sign> out;
    if (!ray_mesh::Read(a, nullptr, mesh)) return out;
    const std::array<float, 16>& m = state.transforms[kWorld];
    const auto way = [&](const Vec3& v) {
        return Vec3{v[0] * m[0] + v[1] * m[4] + v[2] * m[8], v[0] * m[1] + v[1] * m[5] + v[2] * m[9],
                    v[0] * m[2] + v[1] * m[6] + v[2] * m[10]};
    };
    for (size_t t = 0; t + 2 < mesh.triangles.size(); t += 3) {
        const rays::Vertex* v[3];
        Vec3 p[3];
        for (size_t i = 0; i < 3; i++) {
            v[i] = &mesh.vertices[mesh.triangles[t + i]];
            p[i] = way({v[i]->place[0], v[i]->place[1], v[i]->place[2]}) + Vec3{m[12], m[13], m[14]};
        }
        const Vec3 one = p[1] - p[0], two = p[2] - p[0];
        const float u1 = v[1]->uv[0] - v[0]->uv[0], v1 = v[1]->uv[1] - v[0]->uv[1];
        const float u2 = v[2]->uv[0] - v[0]->uv[0], v2 = v[2]->uv[1] - v[0]->uv[1], area = u1 * v2 - u2 * v1;
        if (std::abs(area) < 1e-6f) continue;
        const Vec3 by_u = (one * v2 - two * v1) * (1 / area), by_v = (two * u1 - one * u2) * (1 / area);
        const float u = (v[0]->uv[0] + v[1]->uv[0] + v[2]->uv[0]) / 3,
                    w = (v[0]->uv[1] + v[1]->uv[1] + v[2]->uv[1]) / 3;
        const float in_u = u - std::floor(u), in_v = w - std::floor(w);
        const size_t part = known.layout == kThree     ? (in_v > 0.5f   ? 0
                                                          : in_u > 0.5f ? 2
                                                                        : 1)
                            : known.layout == kColumns ? std::min(size_t(in_u * 3), size_t(2))
                                                       : 0;
        if (known.parts[part].what == kPainted) continue;
        const Box& box = kBoxes[known.layout][part];
        const Vec3 middle = p[0] + by_u * (std::floor(u) + box.u + box.wide / 2 - v[0]->uv[0]) +
                            by_v * (std::floor(w) + box.v + box.high / 2 - v[0]->uv[1]);
        const Vec3 cross = Cross(one, two);
        const float wide = Length(by_u) * box.wide, high = Length(by_v) * box.high, long_ = Length(cross);
        if (long_ < 1e-6f || wide < 0.05f || wide > 40 || high > 40) continue;
        const Vec3 faces = cross * (1 / long_);
        const auto same = [&](const Sign& s) {
            return s.part == part && Length(s.middle - middle) < 0.3f && Dot(s.faces, faces) > 0.9f;
        };
        if (std::ranges::any_of(out, same)) continue;
        // by metres, as a far drawing of the block has them near enough where the near one does; where it is in what is
        // drawn, which may turn, and where that is
        const Vec3 from = middle - Vec3{m[12], m[13], m[14]};
        int32_t cell[6];
        for (size_t i = 0; i < 3; i++) {
            cell[i] = int32_t(std::floor(m[12 + i]));
            cell[3 + i] = int32_t(std::floor(Dot(from, {m[i * 4], m[i * 4 + 1], m[i * 4 + 2]}) + 0.01f));
        }
        const uint32_t seed = uint32_t(gpu::Hash(cell, sizeof(cell)));
        // the game dyes the same sheet in other colours from shop to shop
        Vec3 dye{}, colour = Colour(known.parts[part].colour);
        for (int i = 0; i < 3; i++)
            for (const rays::Vertex* corner : v) dye[size_t(i)] += float(corner->colour >> (8 * i) & 255);
        const float most = std::max(std::ranges::max(dye), 1.0f);
        for (size_t i = 0; i < 3; i++) colour[i] *= dye[i] / most;
        const bool neon = known.parts[part].what == kNeon;
        out.push_back({.middle = middle,
                       .faces = faces,
                       .along = by_u * (2 / (box.wide * Dot(by_u, by_u))),
                       .colour = colour,
                       .size = std::sqrt(wide * high),
                       .part = uint8_t(part),
                       .neon = neon,
                       .two_sided = !state.rs[gpu::kRsCullMode],
                       .fault = FaultOf(seed, neon),
                       .seed = seed});
    }
    return out;
}

const Known* Told(const gpu::State& state) {
    const size_t at = size_t(state.vsc[kMark][3]) >> 3;
    return at < std::size(kKnown) ? &kKnown[at] : nullptr;
}

Light LightOf(const Sign& s, float now) {
    const float works = s.fault == kHalf ? 0.65f : Working(s, now);
    const float strength = (s.neon ? 1.15f : 0.45f) * std::clamp(s.size / 1.8f, 0.35f, 1.3f) * works;
    return {.place = s.middle + s.faces * 0.5f,
            .reach = std::clamp(4 + 3 * s.size, 5.0f, 14.0f),
            .colour = s.colour * strength,
            .city = 0.8f,
            .direction = s.faces,
            .cone = s.two_sided ? light_sources::kAllAround : -0.1f,
            .ground = 1,
            .core = std::clamp(s.size * 1.3f, 1.2f, 4.0f)};
}

bool Put(std::string& in, std::string_view what, std::string_view by) {
    const size_t at = in.rfind(what);
    if (at == std::string::npos) return false;
    in.replace(at, what.size(), by);
    return true;
}

}  // namespace

namespace live_signs {

void BeforeDraw(gpu::State& state) {
    const Known* known = effects::g_live_signs && CanBe(state) ? Find(state) : nullptr;
    g_changed = known != nullptr;
    if (!g_changed) return;
    std::copy_n(state.vsc.begin() + kMark, g_kept.size(), g_kept.begin());
    int neon = 0, box = 0;
    for (int i = 0; i < 3; i++) {
        neon |= (known->parts[size_t(i)].what == kNeon) << i;
        box |= (known->parts[size_t(i)].what == kBox) << i;
    }
    // with the boxes goes which sheet it is, for the render thread
    state.vsc[kMark] = {kMarked, float(known->layout), float(neon), float(box | (known - kKnown) << 3)};
    // the axes of the world and its middle, as the camera sees them
    const std::array<float, 16>& view = state.transforms[kView];
    for (size_t i = 0; i < 3; i++)
        state.vsc[kMark + 1 + i] = {view[i * 4], view[i * 4 + 1], view[i * 4 + 2], view[12 + i]};
}

void AfterDraw(gpu::State& state) {
    if (g_changed) std::ranges::copy(g_kept, state.vsc.begin() + kMark);
    g_changed = false;
}

void Add(const Camera& camera, std::vector<Light>& out) {
    if (!effects::g_live_signs || menus::InGarage() || menus::InFrontEnd()) return;
    const float now = weather::Seconds();
    std::vector<std::pair<float, Light>> lights;
    std::lock_guard lock(g_lock);
    if (const uint32_t city = kernel::R32(kCityMade); std::exchange(g_city, city) != city) g_blocks.clear();
    std::erase_if(g_blocks, [&](const auto& block) { return std::abs(now - block.second.seen) > kKept; });
    std::vector<const Sign*> taken;
    for (const auto& [_, block] : g_blocks) {
        for (const Sign& s : block.signs) {
            const float away = Length(s.middle - camera.place);
            if (away > kFar) continue;
            // a block has other drawings of itself, for afar
            if (std::ranges::any_of(taken, [&](const Sign* other) {
                    return Length(other->middle - s.middle) < 0.6f && Dot(other->faces, s.faces) > 0.5f;
                }))
                continue;
            taken.push_back(&s);
            Light light = LightOf(s, now);
            light.colour = light.colour * std::clamp((kFar - away) / (kFar - kFadeFrom), 0.0f, 1.0f);
            // by its size and not by how bright it is now, or others would come and go as it blinks
            lights.push_back({(s.neon ? 1.0f : 0.4f) * light.reach / std::max(away, 5.0f), light});
        }
    }
    std::ranges::sort(lights, std::greater<>(), &std::pair<float, Light>::first);
    const float cut = lights.size() > kMostLights ? lights[kMostLights].first : 0;
    for (size_t i = 0; i < std::min(lights.size(), kMostLights); i++) {
        auto& [weight, light] = lights[i];
        // the last ones fade, or they would come and go as others take their place
        if (cut > 0) light.colour = light.colour * std::min((weight - cut) / (0.4f * cut), 1.0f);
        if (std::ranges::max(light.colour) > 0.02f) out.push_back(light);
    }
}

void Draw(const gpu::State& state, const gpu::Assembled& geometry) {
    g_drawing = false;
    if (state.vsc[kMark][0] != kMarked || !CanBe(state)) return;
    const Known* known = Told(state);
    const uint64_t shape = known ? ray_mesh::Key(geometry, nullptr) : 0;
    if (!shape) return;
    const auto& world = state.transforms[kWorld];
    const uint64_t key = gpu::Hash(&world[12], 3 * sizeof(float), shape ^ known->key);
    const uint64_t turned = gpu::Hash(world.data(), sizeof(world));
    const float now = weather::Seconds();
    std::lock_guard lock(g_lock);
    auto [at, fresh] = g_blocks.try_emplace(key);
    if (fresh || at->second.turned != turned) at->second.signs = Read(state, geometry, *known);
    at->second.turned = turned;
    at->second.seen = now;
    size_t count = 0;
    for (const Sign& s : at->second.signs) {
        if (s.fault == kNone || count == kMostFaults) continue;
        const int half = s.fault == kHalf ? (s.seed & 1) + 1 : 0;
        g_failing[count * 2] = {s.middle[0], s.middle[1], s.middle[2], Working(s, now)};
        g_failing[count * 2 + 1] = {s.along[0], s.along[1], s.along[2], float(s.part + half * 8)};
        count++;
    }
    if (count < kMostFaults) g_failing[count * 2][3] = -1;
    g_drawing = true;
}

void Constants(float (*registers)[4]) {
    if (g_drawing) std::memcpy(registers[kFaults], g_failing.data(), sizeof(g_failing));
}

uint32_t Variant(const gpu::State& state) { return g_drawing && Marked(state) ? kVariant : 0; }

std::string Vertex(std::string hlsl) {
    Put(hlsl, "    o.tc2 = oT2;\n", "    o.tc2 = float4(vp, 1);\n");
    return hlsl;
}

std::string Pixel(std::string hlsl) {
    if (hlsl.find("float4 t0 = ") == std::string::npos) return hlsl;
    Put(hlsl, "return outc;",
        "return Shining(outc, t0.rgb * v0.rgb / max(max(v0.r, max(v0.g, v0.b)), 0.01), tc0.xy, i.tc2.xyz, "
        "saturate(i.fogamt));");
    Put(hlsl, "float4 main(", std::string(kHlsl) + "float4 main(");
    return hlsl;
}

}  // namespace live_signs
