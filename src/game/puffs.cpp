// Smoke of tyres, dust and the spray behind cars. The console lays flat pictures over the scene, all of one grey
// whatever light there is, cut in a straight line where they meet the road. The game goes on deciding where each is, how
// large and how thick: its quads are taken out of its draws, and each is drawn as a ball of smoke, thinner at its edges
// and where something stands in it, with curls that are its own and go with it, and lit by the lamps around.
//
// The game makes a puff as thick as it will ever be, and with its 300 all in use takes some away before they are gone.
// So each is followed from one frame to the next, to come up slowly and to thin out on its own when the game drops it.
#include "game/puffs.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <span>

#include "common/effects.h"
#include "game/air.h"
#include "game/frame_time.h"
#include "game/light_hlsl.h"
#include "game/smoke_shade.h"
#include "game/steam.h"
#include "game/tyre_smoke.h"
#include "game/weather.h"
#include "gpu/texture.h"
#include "xdk/d3d8.h"

using namespace scene;

namespace {

enum Kind : uint32_t { kNone, kSmoke, kDust, kMist, kDrops, kExhaust, kTyre };

// All particles come from two pictures of 256 x 256: the city's, of 8 x 8 parts, the same ones in every city, and the
// cars', of 4 x 4
constexpr uint32_t kSide = 256;
constexpr uint32_t kFormat = 0x142;                 // of the vertices: place, colour and one texture
constexpr size_t kVertex = 6, kQuad = 4 * kVertex;  // numbers in one

Kind OfCity(int part) {
    switch (part) {
        case 29:
        case 30:
        case 40:
        case 41:
        case 42:
        case 43:
            return kSmoke;
        case 54:
            return kTyre;
        case 48:
        case 49:
            return kDust;
        case 34:
            return kExhaust;
        case 32:
        case 33:
            return kDrops;
        default:
            return kNone;
    }
}
Kind OfCars(int part) { return part == 9 || part == 12 || part == 13 ? kSmoke : part == 10 ? kDrops : kNone; }

struct Puff {
    float place[3], wide;  // as the camera sees it; half its width
    float colour[4];
    float along[2];   // half its height, to the right and up
    float kind, own;  // a number that is its own, and its age as the part after the point
};
constexpr size_t kFloats = sizeof(Puff) / sizeof(float), kAirFloats = sizeof(air::Air) / sizeof(float);
constexpr size_t kMost = 300;                    // in one pass
constexpr float kLeast = 0.004f, kNear = -0.3f;  // strength that shows, and how far ahead of the camera one has to be
struct Head {
    air::Air air;
    smoke_shade::Map smoke;
};
static_assert(sizeof(Head) + kMost * sizeof(Puff) <= gpu::kPassBytes);

const char* const kHlsl =
    AIR_HLSL(SMOKE_MAP "float4 puffs[900];") "Texture2D<float4> smoke : register(t1);" SMOKE_HLSL R"(
struct Out {
    float4 at : SV_Position;
    float2 part : PART;  // of the ball, -1 to 1
    nointerpolation uint which : WHICH;
    nointerpolation float3 all : ALL;    // light from everywhere
    nointerpolation float3 one : ONE;    // and that which has a side
    nointerpolation float3 side : SIDE;
};

static const float3 SKY = float3(0.98, 1.00, 1.05);  // of the lit city, which leaves smoke as light as the console's
static const float AGES = 16;                           // seconds in the part after the point
static const float WIDER = 1.7;                        // than its picture: it thins out over a longer way

Out place_puff(uint id : SV_VertexID) {
    Out o = (Out)0;
    uint which = id / 6;
    float2 corner = float2(id % 6 == 1 || id % 6 == 2 || id % 6 == 4 ? 1 : -1, id % 6 == 2 || id % 6 == 4 || id % 6 == 5 ? 1 : -1);
    float4 a = puffs[which * 3], c = puffs[which * 3 + 2];
    float high = length(c.xy);
    float2 along = c.xy / max(high, 1e-4), across = float2(along.y, -along.x);
    float3 at = a.xyz + float3(across * corner.x * a.w * WIDER + along * corner.y * high * WIDER, 0);
    o.part = corner;
    o.which = which;
    if (at.z > -0.3) {
        o.at = float4(2, 2, 0, 1);
        return o;
    }
    o.at = Corner(Pixel(at));
    float3 sum = SKY, one = 0, side = 0, here = place + World(a.xyz);
    // the ways that lead out of a cloud: what is deep in it gets less of the sky's light, and of a lamp's behind it
    sum *= lerp(1, PastSmoke(here, float3(0, 1, 0), 6, 0.5), 0.55);
    for (uint i = 0; i < uint(lights); i++) {
        Light l = Sent(i);
        float3 to = l.lamp - a.xyz;
        float away = length(to);
        to /= max(away, 1e-3);
        // within a cloud light goes everywhere: a lamp right beside it is no brighter than one a little off
        float3 light = l.colour * InAir(l, to, max(away, 0.7));
        if (max(light.r, max(light.g, light.b)) > 0.01) light *= lerp(1, PastSmoke(here, World(to), away, 0.5), 0.8);
        // smoke sends on more of the light that comes from behind it
        light *= 0.75 + 0.6 * saturate(dot(to, normalize(a.xyz)));
        sum += light * 0.7;
        one += light * 1.4;
        side += to * max(light.r, max(light.g, light.b));
    }
    o.all = sum;
    o.one = one;
    o.side = side / max(length(side), 1e-4);
    return o;
}

float Noise(float3 p) {
    float3 cell = floor(p), f = p - cell;
    f = f * f * (3 - 2 * f);
    float4 low = float4(Random(cell), Random(cell + float3(1, 0, 0)), Random(cell + float3(0, 1, 0)), Random(cell + float3(1, 1, 0)));
    float4 high = float4(Random(cell + float3(0, 0, 1)), Random(cell + float3(1, 0, 1)), Random(cell + float3(0, 1, 1)), Random(cell + 1));
    float4 both = lerp(low, high, f.z);
    float2 row = lerp(both.xz, both.yw, f.x);
    return lerp(row.x, row.y, f.y);
}

float4 puff(Out i) : SV_Target {
    float inside = 1 - dot(i.part, i.part);
    if (inside <= 0.22) return 0;  // where next to nothing is left of it
    float4 a = puffs[i.which * 3], colour = puffs[i.which * 3 + 1], c = puffs[i.which * 3 + 2];
    float kind = c.z, radius = min(a.w, length(c.xy)) * WIDER;
    // the ball between its near side and what the picture shows in it
    float away = -a.z, deep = radius * sqrt(inside);
    float begin = max(away - deep, 0.4), end = min(away + deep, Ahead(i.at.xy));
    float chord = (end - begin) / (2 * radius);
    if (chord <= 0) return 0;
    float3 way = float3((i.at.xy - middle) / scale * float2(wide, high), -1);
    float3 there = place + World(way * (begin + (end - begin) * 0.35));
    // The curls are the puff's own: they go where it goes, grow as it does, turn slowly over and, as it gets old, come
    // apart. Held by the world, they would slide through smoke that stands
    float own = floor(c.w), age = frac(c.w) * AGES, by = kind > 2.5 ? 2.3 : 1.5, grain = 0;
    float3 p = World(way * (begin + (end - begin) * 0.35) - a.xyz) / radius * by;
    p += float3(own * 7.3, own * 3.1 - age * 0.25, own * 5.7 + age * 0.2);
    // waves across one another bend it into curls, at far less than another noise takes
    p += sin(p.yzx * 1.3 + float3(0, 1.9, 4.1)) * 0.75;
    p += sin(p.zxy * 2.3 + float3(2.7, 0.4, 5.3)) * 0.35;
    grain = Noise(p) * 0.5 + Noise(p * 2.1 + 7) * 0.3 + Noise(p * 4.3 + 19) * 0.2;
    float apart = 0.16 * saturate(age / 3);
    grain = smoothstep(0.24 + apart, 0.74 + apart, grain);
    if (kind > 3.5) grain = grain * 0.6 + 0.9 * pow(Noise(there * float3(38, 16, 38) + float3(0, seconds * 60, 0)), 4);
    float thick = saturate(inside * inside * 1.7 - (1 - grain) * 0.75) * 1.5;
    float strength = colour.a * (kind < 2.5 ? 0.7 : 0.6);
    float opaque = 1 - exp(-chord * thick * strength);
    opaque *= smoothstep(0.5, 6, away);  // the camera is not to be blinded
    // the ball's own roundness, broken up by the grain
    float2 along = normalize(c.xy), across = float2(along.y, -along.x);
    float3 faces = float3(across * i.part.x + along * i.part.y, sqrt(inside));
    faces = normalize(faces + (grain - 0.5) * 1.6 * float3(i.part, 0));
    float lit = saturate(dot(faces, i.side) * 0.5 + 0.5);
    float3 light = i.all + i.one * lit * lit;
    // the sky lights it from above, and little gets into its folds
    light *= (0.55 + 0.75 * grain) * lerp(0.75, 1.2, saturate(dot(faces, up) * 0.5 + 0.5));
    light *= colour.rgb;
    light /= 1 + max(light.r, max(light.g, light.b)) / 1.1;
    return float4(light * opaque, opaque);
}
)";

// one followed through the frames
struct Followed {
    Vec3 place, speed;                // in the world
    Puff puff;                        // as the game last had it
    float age = 0, left = 1;          // seconds, and the part of it still there once the game has dropped it
    int own = 0;                      // tells its curls from the others'
    bool seen = true, moves = false;  // it was there twice, so its speed is known
    bool taken = true;                // by a puff of the picture being made
    bool heard = false;               // of a wheel whose smoke tyre_smoke.cpp has
};
constexpr int kOwn = 64;                      // of them that differ
constexpr float kAges = 16;                   // seconds, as the shader has it
constexpr float kRise = 0.35f, kFall = 0.6f;  // seconds to come up, and to go when dropped
constexpr float kGap = 0.25f;                 // seconds without a frame after which nothing is the same any more
std::vector<Followed> g_followed;
float g_seconds = 0;  // of play, at the last frame
int g_made = 0;

struct Collected {
    bool open = false;
    Camera camera;
    air::Air air;
    std::vector<Puff> puffs;
};
Collected g_now;

// the game's own puffs are to be drawn here
bool RealSmoke() { return effects::g_particles && effects::g_real_smoke; }

int Part(float at, int parts) { return int(at * float(parts) + 0.02f); }

// what a quad shows, by the part of its picture
Kind KindOf(const float* quad) {
    float left = std::min(quad[4], quad[kVertex * 2 + 4]), right = std::max(quad[4], quad[kVertex * 2 + 4]);
    float top = std::min(quad[5], quad[kVertex * 2 + 5]);
    if (left < 0 || top < 0 || right > 1.01f) return kNone;
    float wide = right - left;
    if (wide > 0.11f && wide < 0.13f) return OfCity(Part(left, 8) + 8 * Part(top, 8));
    if (wide > 0.23f && wide < 0.26f) return OfCars(Part(left, 4) + 4 * Part(top, 4));
    return kNone;
}

Puff PuffOf(const float* quad, Kind kind) {
    const Camera& c = g_now.camera;
    Vec3 corner[4];
    for (int i = 0; i < 4; i++) {
        Vec3 to = Vec3{quad[i * kVertex], quad[i * kVertex + 1], quad[i * kVertex + 2]} - c.place;
        corner[i] = {Dot(to, c.right), Dot(to, c.up), Dot(to, c.back)};
    }
    Vec3 middle = (corner[0] + corner[2]) * 0.5f;
    Vec3 across = (corner[1] - corner[0]) * 0.5f, along = (corner[2] - corner[1]) * 0.5f;
    uint32_t colour = std::bit_cast<uint32_t>(quad[3]);
    auto channel = [&](int shift) { return float(colour >> shift & 0xFF) / 255; };
    return {.place = {middle[0], middle[1], middle[2]},
            .wide = std::sqrt(Dot(across, across)),
            .colour = {channel(16), channel(8), channel(0), channel(24)},
            .along = {along[0], along[1]},
            .kind = float(kind)};
}

Vec3 InWorld(const Camera& c, const Puff& p) {
    return c.place + c.right * p.place[0] + c.up * p.place[1] + c.back * p.place[2];
}

// The one a puff was a frame ago
Followed* Before(const Puff& puff, Vec3 place, float passed, size_t many) {
    constexpr float kFar = 0.15f, kFastest = 8;     // metres, and in a second
    constexpr float kThicker = 0.001f, kThins = 4;  // of its strength, and in a second
    Followed* best = nullptr;
    float least = 1e9f;
    for (Followed& f : std::span(g_followed).first(many)) {
        const float thinner = f.puff.colour[3] - puff.colour[3];
        if (f.taken || f.puff.kind != puff.kind || thinner < -kThicker || thinner > 0.01f + kThins * passed) continue;
        Vec3 to = place - f.place;
        float away = Dot(to, to);
        // where one made a frame ago goes is not known yet
        float far = kFar + (f.moves ? 0 : kFastest * passed);
        if (away >= least || away > far * far) continue;
        least = away;
        best = &f;
    }
    return best;
}

// Its thickness is that of the shader, evened out over its curls, and twice as much: light goes through far more of the
// cloud than a look does, and a true shadow would hardly be seen
void Shade(const Vec3& place, const Puff& p, std::vector<smoke_shade::Ball>& out) {
    constexpr float kShare = 1.5f, kWider = 1.4f;
    const float radius = std::min(p.wide, std::hypot(p.along[0], p.along[1])) * kWider;
    if (p.colour[3] > kLeast) out.push_back({{place[0], place[1], place[2]}, radius, p.colour[3] * kShare});
}

// what is drawn of the puffs the game has now, and of those it dropped; `shade`, all of them, behind the camera too
void Follow(const Camera& camera, std::vector<Puff>& puffs, std::vector<smoke_shade::Ball>& shade) {
    const float now = weather::Seconds(), passed = now - g_seconds;
    g_seconds = now;
    if (passed < 0 || passed > kGap) {
        g_followed.clear();
        tyre_smoke::Clear();
    }
    // In a second view of the same moment, in split screen, and in every picture of a pause they are where they were
    for (Followed& f : g_followed) f.taken = false;
    if (passed > 0) {
        if (RealSmoke()) tyre_smoke::Step(std::min(passed, kGap), camera.place);
        for (Followed& f : g_followed) {
            if (!f.seen) {
                f.left -= passed / kFall;
                f.speed = f.speed * (1 - 2 * passed);  // the air slows it
            } else {
                f.age += passed;
            }
            f.place = f.place + f.speed * passed;
            f.seen = false;
        }
        std::erase_if(g_followed, [](const Followed& f) { return f.left <= 0; });
    }
    const size_t many = g_followed.size();
    // They only get thinner. So the thinnest, which are the oldest, choose first, or one just made would be taken for the
    // one made before it at the same place
    std::ranges::sort(puffs, {}, [](const Puff& p) { return p.colour[3]; });
    for (const Puff& puff : puffs) {
        Vec3 place = InWorld(camera, puff);
        Followed* f = Before(puff, place, std::max(passed, 0.0f), many);
        if (!f) {
            const bool heard =
                puff.kind == kTyre &&
                tyre_smoke::Hear(place, {puff.colour[0], puff.colour[1], puff.colour[2]}, puff.colour[3]);
            g_followed.push_back({.place = place, .speed = {}, .puff = puff, .own = g_made++ % kOwn, .heard = heard});
            continue;
        }
        // from where it was, as the place was moved on by the speed already
        if (passed > 0) f->speed = f->speed + (place - f->place) * (1 / passed);
        f->moves = f->moves || passed > 0;
        f->place = place;
        f->puff = puff;
        f->left = 1;
        f->seen = f->taken = true;
    }
    puffs.clear();
    for (const Followed& f : g_followed) {
        if (f.heard) continue;
        Vec3 to = f.place - camera.place;
        Puff puff = f.puff;
        if (puff.kind == kTyre) puff.kind = kSmoke;
        puff.place[0] = Dot(to, camera.right);
        puff.place[1] = Dot(to, camera.up);
        puff.place[2] = Dot(to, camera.back);
        puff.own = float(f.own) + std::min(f.age / kAges, 0.99f);
        float risen = std::min(f.age / kRise, 1.0f);
        puff.colour[3] *= risen * risen * (3 - 2 * risen) * f.left;
        Shade(f.place, puff, shade);
        if (puff.colour[3] > kLeast && puff.place[2] < kNear) puffs.push_back(puff);
    }
    auto add = [&](const auto& cloud, const Vec3& colour, float half, float strength) {
        const Vec3 to = cloud.place - camera.place;
        Puff puff{.place = {Dot(to, camera.right), Dot(to, camera.up), Dot(to, camera.back)},
                  .wide = half,
                  .colour = {colour[0], colour[1], colour[2], strength},
                  .along = {0, half},
                  .kind = kSmoke,
                  .own = float(cloud.own) + cloud.age / kAges};
        Shade(cloud.place, puff, shade);
        if (puff.colour[3] > kLeast && puff.place[2] < kNear) puffs.push_back(puff);
    };
    if (RealSmoke()) {
        for (const tyre_smoke::Cloud& cloud : tyre_smoke::All())
            add(cloud, cloud.colour, tyre_smoke::Half(cloud), tyre_smoke::Strength(cloud));
    }
    if (steam::Wanted()) {
        for (const steam::Cloud& cloud : steam::All())
            add(cloud, {0.86f, 0.89f, 0.93f}, steam::Half(cloud), steam::Strength(cloud));
    }
}

}  // namespace

namespace puffs {

bool Wanted() { return RealSmoke() || steam::Wanted(); }

void Begin(const Camera& camera, const std::vector<light_sources::Light>& lights) {
    g_now.open = true;
    g_now.camera = camera;
    g_now.air = air::Of(camera, lights);
    g_now.puffs.clear();
}

bool Take(const gpu::State& state, std::vector<uint32_t>* vertices, uint32_t stride) {
    if (!g_now.open || !RealSmoke() || !vertices || stride != kVertex * 4 || state.vs_handle != kFormat ||
        !state.textures[0])
        return false;
    if (vertices->empty() || vertices->size() % kQuad) return false;
    gpu::TextureDesc d;
    if (!gpu::Describe(state.textures[0], d) || d.width != kSide || d.height != kSide) return false;
    bool rains = weather::Ground() >= 0.4f;
    size_t left = 0;
    for (size_t i = 0; i < vertices->size(); i += kQuad) {
        float quad[kQuad];
        std::memcpy(quad, vertices->data() + i, sizeof(quad));
        Kind kind = KindOf(quad);
        if (kind == kNone) {
            left++;
            continue;
        }
        if ((kind == kSmoke || kind == kTyre) && rains) kind = kMist;
        // thinner than the smoke of tyres, and as white in rain
        float share = kind == kExhaust ? 0.35f : 1;
        if (kind == kExhaust) kind = kSmoke;
        Puff puff = PuffOf(quad, kind);
        puff.colour[3] *= share;
        g_now.puffs.push_back(puff);
        // what stays of the draw must not show it
        for (size_t j = 1; j < 4; j++)
            std::copy_n(vertices->begin() + ptrdiff_t(i), 3, vertices->begin() + ptrdiff_t(i + j * kVertex));
    }
    return left == 0;
}

void Send() {
    if (!g_now.open) return;
    g_now.open = false;
    std::vector<Puff>& all = g_now.puffs;
    static std::vector<smoke_shade::Ball> shade;
    shade.clear();
    Follow(g_now.camera, all, shade);
    if (!smoke_shade::Wanted()) shade.clear();
    smoke_shade::Send(g_now.camera, shade);
    frame_parts::g_counts[frame_parts::kPuffs] = uint32_t(all.size());
    if (all.empty()) return;
    std::ranges::sort(all, {}, [](const Puff& p) { return p.place[2]; });  // the farthest first
    std::vector<float> values(kAirFloats + all.size() * kFloats);
    std::memcpy(values.data(), &g_now.air, sizeof(air::Air));
    std::memcpy(values.data() + kAirFloats, all.data(), all.size() * sizeof(Puff));
    d3d::Post(scene::kPuffs, values.data(), uint32_t(values.size()));
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    if (count <= kAirFloats) return;
    Head head;
    std::memcpy(&head.air, values, sizeof(head.air));
    gpu::TargetBase* picture = nullptr;
    gpu::PassInfo pass{.hlsl = kHlsl, .vs = "place_puff", .ps = "puff", .blend = gpu::PassBlend::Over};
    pass.in[0] = air::Fit(context, state, head.air, picture, pass.rect);
    pass.in[1] = smoke_shade::Find(context, head.smoke);
    pass.vertex_reads = true;
    if (!pass.in[0]) return;
    size_t all = (count - kAirFloats) / kFloats;
    std::vector<uint8_t> bytes(gpu::kPassBytes);
    std::memcpy(bytes.data(), &head, sizeof(head));
    pass.constants = bytes.data();
    for (size_t i = 0; i < all; i += kMost) {
        size_t some = std::min(all - i, kMost);
        std::memcpy(bytes.data() + sizeof(head), values + kAirFloats + i * kFloats, some * sizeof(Puff));
        pass.bytes = sizeof(head) + some * sizeof(Puff);
        pass.vertices = uint32_t(some * 6);
        context.RunPass(pass, *picture);
    }
}

}  // namespace puffs
