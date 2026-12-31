// Rain. The console draws a few large sheets with streaks painted on them, of one grey, and flat splashes that nothing
// lights. Here each drop is a thin streak of its own in a box of air that goes with the camera, as long as it moves
// while a picture is taken, and has the light of the lamps around: it shows under them and is hardly seen in the dark.
// Where drops land, small crowns of water stand up from the road.
#include "game/rain.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "common/effects.h"
#include "game/air.h"
#include "game/city_shape.h"
#include "game/race_cars.h"
#include "game/light_hlsl.h"
#include "game/weather.h"
#include "game/wet_road.h"
#include "gpu/texture.h"
#include "xdk/d3d8.h"
#include "xdk/hle.h"

using namespace scene;

namespace {

// the console's pictures of rain, by the hash of their pixels. Its sheets come from a class that also makes the snow of
// Detroit, with another picture: that stays
constexpr uint64_t kSheet = 0xCD3FCD1BA28AC94E, kSplash = 0xF56BFE517ECDFE9E;
constexpr uint32_t kFormat = 0x142;  // of the vertices: place, colour and one texture
constexpr size_t kVertex = 6;
constexpr float kSheetAlpha = 137.0f / 255;  // of a sheet at its strongest: the game has less where rain does not reach

constexpr Vec3 kFall = {0.9f, -9.0f, 0.5f};  // metres a second, with a little wind
constexpr float kShutter = 1.0f / 55;        // seconds a picture takes
constexpr float kLongest = 1.4f;             // metres of a streak
constexpr float kFastest = 120;              // of the camera, in metres a second: beyond it, it was moved
// At 30 km/h rain already comes in at half a right angle, which on a screen looks like a storm. Slow cameras take some
// of the air along, and at this many metres a second half of the speed is felt
constexpr float kHalfFelt = 45;
constexpr uint32_t kDrops = 13000;
constexpr float kWhole = 520;  // metres that hold both boxes of the shader a whole number of times

// a car near the camera, lying flat: its middle, the lowest of its body, half its sizes and the way it points
struct Roof {
    float middle[2], bottom, half_wide;
    float along[2], half_long, unused;
};
constexpr size_t kRoofs = 4;

struct Constants {
    air::Air air;
    float moved[3], drops;  // how far the drops have fallen, within their boxes; how many of them, 0 to 1
    float streak[3], splashes;
    city_shape::Cover cover;
    Roof cars[kRoofs];
};
constexpr uint32_t kFloats = sizeof(Constants) / sizeof(float);

const char* const kHlsl =
    AIR_HLSL("float3 moved; float drops; float3 streak; float splashes;" COVER_CONSTANTS "float4 cars[8];") R"(
Texture2D<float4> road : register(t1);  // of wet_road.cpp: how wet, and metres ahead
Texture2D<float4> tops : register(t2);
)" COVER_HLSL R"(

struct Out {
    float4 at : SV_Position;
    float2 part : PART;
    nointerpolation float3 light : LIGHT;
    nointerpolation float away : AWAY;
    nointerpolation float3 world : WORLD;
};

static const float3 SKY = float3(0.075, 0.08, 0.095);  // what the night leaves in the air of a lit city
static const uint NEAR_DROPS = 5000;                   // in the small box, the others are in the large one
static const float WIDE = 0.0042;                      // metres

float3 Lit(float3 at, float all, float ahead) {
    float3 sum = SKY;
    float3 way = normalize(at);
    for (uint i = 0; i < uint(lights); i++) {
        Light l = Sent(i);
        float3 to = l.lamp - at;
        float away = length(to);
        to /= max(away, 1e-3);
        // water sends most of the light on, a little to the side: a drop shows best before a lamp
        float on = saturate(dot(to, way));
        // The small lamps are those at the back of cars, which the camera follows: with all their light they made every
        // drop before it red. And a drop shows all that is around it, so no lamp has it for its colour alone
        float3 colour = lerp(l.colour, dot(l.colour, 1.0 / 3), 0.35) * saturate(l.core / 4);
        sum += colour * InAir(l, to, max(away, 0.6)) * (all + ahead * on * on * on);
    }
    return sum;
}

Out place_drop(uint id : SV_VertexID) {
    Out o = (Out)0;
    o.at = float4(2, 2, 0, 1);
    uint which = id / 6, corner = id % 6;
    float box = which < NEAR_DROPS ? 13 : 40;
    float3 start = float3(Random(float3(which, 1, 0)), Random(float3(which, 2, 0)), Random(float3(which, 3, 0))) * box;
    if (Random(float3(which, 5, 0)) >= drops) return o;
    // the box is a little ahead of the camera, and what leaves it on one side comes in on the other
    float3 middle_of = place - back * box * 0.36;
    float3 from = frac((start + moved - middle_of) / box + 0.5) * box - 0.5 * box - back * box * 0.36;
    float3 head = Seen(from), tail = Seen(from - streak);
    if (head.z > -0.5 || tail.z > -0.5) return o;
    float2 a = Pixel(head), b = Pixel(tail);
    float2 way = a - b;
    float along = length(way);
    way = along > 0.01 ? way / along : float2(0, 1);
    float3 mid = (head + tail) * 0.5;
    float away = length(mid), true_wide = WIDE * (0.6 + 0.8 * Random(float3(which, 4, 0))) / -mid.z / high * abs(scale.y);
    // a drop thinner than a pixel is a faint one of a whole pixel
    float wide_ = max(true_wide, 1.3);
    float strong = true_wide / wide_ * (0.5 + 0.5 * drops) * amount;
    strong *= smoothstep(0.5, 1.6, away) * saturate((box * 0.8 - away) / (box * 0.25));
    strong *= which < NEAR_DROPS ? 1 : smoothstep(4, 9, away);
    if (strong < 0.004) return o;
    float2 side = float2(way.y, -way.x);
    float x = corner == 1 || corner == 2 || corner == 4 ? 1 : -1, y = corner == 2 || corner == 4 || corner == 5 ? 1 : 0;
    o.at = Corner(lerp(b - way * wide_ * 0.5, a + way * wide_ * 0.5, y) + side * x * wide_ * 0.5);
    o.part = float2(x, y);
    // the longer a streak, the less of its light at each place
    float3 light = Lit(mid, 0.45, 2.6) * strong / sqrt(1 + length(streak) * 2.5);
    o.light = light / (1 + max(light.r, max(light.g, light.b)) / 0.8);
    o.away = -mid.z;
    o.world = place + World(mid);
    return o;
}

float4 drop(Out i) : SV_Target {
    if (Covered(i.world)) return 0;
    float shown = saturate((Ahead(i.at.xy) - i.away) * 4 + 0.5);
    return float4(i.light * shown * saturate(i.part.y * 4) * saturate((1 - i.part.y) * 8) * 1.5, 0);
}

// water thrown up where a drop lands: how much of it is at a place this high over the road. Most drops throw little
float Crown(float2 at, float height, float cells, float seed_) {
    float2 cell = floor(at / cells), in_cell = (frac(at / cells) - 0.5) * cells;
    float beat = seconds * 3.1 + Random(float3(cell, seed_)) * 17, t = frac(beat);
    float3 seed = float3(cell + floor(beat) * float2(7, 19), seed_ + 1);
    if (Random(seed) > 0.75 * amount * splashes) return 0;
    float2 from = in_cell - (float2(Random(seed + 11), Random(seed + 23)) - 0.5) * cells * 0.5;
    float big = Random(seed + 37), away = length(from), shows = 0;
    big = 0.5 + 0.9 * big * big;
    if (away > 0.085 * big) return 0;
    // a thin sheet all around opens and falls back, one side of it higher and brighter, and its edge torn
    float round_ = atan2(from.y, from.x), turned = Random(seed + 5) * 6.28;
    float edge = 0.62 + 0.22 * sin(round_ + turned) + 0.10 * sin(round_ * 5 + turned * 3) + 0.06 * sin(round_ * 13 + turned * 7);
    float tall = 0.028 * big * sin(3.14 * min(t * 1.7, 1)) * edge, ring = (0.004 + 0.026 * sqrt(t)) * big;
    shows += 0.55 * smoothstep(0.42, 0.9, edge) * saturate(1 - abs(away - ring - height * 0.45) / 0.005) * smoothstep(tall, tall * 0.4, height);
    // the ring it leaves on the water
    shows += 0.13 * saturate(1 - abs(away - ring * 1.3) / 0.005) * step(height, 0.004);
    // and small drops that leave its edge, each on a way of its own
    [loop] for (int i = 0; i < 7; i++) {
        float2 chance = float2(Random(seed + 41 + i), Random(seed + 59 + i));
        float way = Random(seed + 73 + i) * 6.28, flown = min(t * (1.1 + 0.6 * chance.y), 1);
        float2 there = float2(cos(way), sin(way)) * (0.008 + (0.022 + 0.046 * chance.x) * flown) * big;
        float over = (0.020 + 0.026 * chance.y) * big * 4 * flown * (1 - flown);
        shows += (0.5 + 1.3 * chance.y) * saturate(1.5 - length(from - there) / 0.0024) * saturate(1.5 - abs(height - over) / 0.0045) * step(flown, 0.98);
    }
    return shows * (1 - t * t);
}

bool OnCar(float3 at) {
    for (int i = 0; i < 8; i += 2) {
        float2 from = at.xz - cars[i].xy, along = cars[i + 1].xy;
        if (at.y > cars[i].z && abs(dot(from, along)) < cars[i + 1].z && abs(dot(from, float2(along.y, -along.x))) < cars[i].w) return true;
    }
    return false;
}

float4 splash(float4 p : SV_Position) : SV_Target {
    static const float FAR = 24;
    float away = Ahead(p.xy);
    if (away > FAR) return 0;
    float3 at = Place(p.xy);
    if (dot(Normal(p.xy, at), up) < 0.93) return 0;
    // not around what stands before the ground, where the depth is of both
    float nearest = min(min(Ahead(p.xy + float2(2, 0)), Ahead(p.xy - float2(2, 0))), min(Ahead(p.xy + float2(0, 2)), Ahead(p.xy - float2(0, 2))));
    if (nearest < away * 0.9 - 0.1) return 0;
    // the road and the pavement only: cars take their drops along. What was drawn before the road tells of those over it,
    // and their boxes of the others
    float kept = road.Load(int3(p.xy, 0)).g;
    if (kept > 0 && abs(kept - away) > 0.03 + 0.01 * away) return 0;
    float3 way = World(normalize(at)), world = place + World(at);
    if (Covered(world) || OnCar(world)) return 0;
    float shows = 0;
    float pixel = away * high / abs(scale.y);
    [loop] for (int i = 0; i < 7; i++) {
        float height = (i + Turn(p.xy)) * 0.006;
        float2 there = world.xz - way.xz / min(way.y, -0.04) * -height;
        shows += Crown(there, height, 0.21, 3) + Crown(there.yx + 9.1, height, 0.33, 8);
    }
    shows *= saturate((FAR - away) / 10) * saturate(0.012 / pixel);
    [branch] if (shows < 0.01) return 0;
    float3 light = Lit(at + up * 0.03, 0.5, 1.6) * min(shows, 1.6) * 0.55;
    return float4(light / (1 + max(light.r, max(light.g, light.b)) / 0.7), 0);
}
)";

struct Collected {
    bool open = false;
    float amount = 0;
    Constants values;
};
Collected g_now;
Vec3 g_last_place;
float g_last_seconds = 0;
float g_fell = 0;
Vec3 g_carried{};  // how far the drops went along with the camera

// how fast the camera goes through the rain, in the world
Vec3 Speed(const Camera& camera) {
    const float now = weather::Seconds(), passed = now - g_last_seconds;
    Vec3 went = camera.place - g_last_place;
    g_last_place = camera.place;
    g_last_seconds = now;
    if (!(passed > 0.001f) || passed > 0.2f) return {};
    const Vec3 speed = went * (1 / passed);
    const float fast = std::sqrt(Dot(speed, speed));
    if (fast > kFastest) return {};
    const float felt = fast / (fast + kHalfFelt);
    g_carried = g_carried + went * (1 - felt);
    for (float& way : g_carried) way = std::fmod(way, kWhole);
    return speed * felt;
}

void Roofs(const Vec3& viewer, Roof (&out)[kRoofs]) {
    constexpr float kRound = 0.15f;  // metres, for mirrors and wings
    std::vector<race_cars::Car> cars = race_cars::List();
    auto away = [&](const race_cars::Car& car) { return Dot(car.place - viewer, car.place - viewer); };
    std::ranges::sort(cars, {}, away);
    for (size_t i = 0; i < std::min(cars.size(), kRoofs); i++) {
        const race_cars::Car& car = cars[i];
        Vec3 middle = car.place;
        for (size_t k = 0; k < 3; k++) middle = middle + car.axes[k] * ((car.low[k] + car.high[k]) / 2);
        const float length = std::max(std::hypot(car.axes[2][0], car.axes[2][2]), 0.01f);
        out[i] = {.middle = {middle[0], middle[2]},
                  .bottom = middle[1] - (car.high[1] - car.low[1]) / 2,
                  .half_wide = (car.high[0] - car.low[0]) / 2 + kRound,
                  .along = {car.axes[2][0] / length, car.axes[2][2] / length},
                  .half_long = (car.high[2] - car.low[2]) / 2 + kRound};
    }
}

}  // namespace

namespace rain {

bool Wanted() {
    return effects::g_rain && (effects::g_rain_drops || effects::g_rain_splashes || effects::g_lens_drops) &&
           weather::Falls() > 0.01f;
}

void Begin(const Camera& camera, const std::vector<light_sources::Light>& lights) {
    g_now.open = true;
    g_now.amount = weather::Now() == weather::kRainy ? 0.0f : 1.0f;  // no sheets of the game tell it then
    Constants& c = g_now.values;
    c = {.air = air::Of(camera, lights),
         .drops = effects::g_rain_drops ? weather::Falls() : 0,
         .splashes = effects::g_rain_splashes ? weather::Falls() : 0};
    if (effects::g_rain_splashes) Roofs(camera.place, c.cars);
    Vec3 streak = (kFall - Speed(camera)) * kShutter;
    for (size_t i = 0; i < 3; i++) c.moved[i] = std::fmod(kFall[i] * c.air.seconds + g_carried[i], kWhole);
    float length = std::sqrt(Dot(streak, streak));
    streak = streak * std::min(1.0f, kLongest / length);
    std::ranges::copy(streak, c.streak);
}

bool Take(const gpu::State& state, const std::vector<uint32_t>* vertices, uint32_t stride) {
    if (!g_now.open || !vertices || vertices->size() < kVertex || stride != kVertex * 4 || state.vs_handle != kFormat ||
        !state.textures[0])
        return false;
    gpu::TextureDesc d;
    if (!gpu::Describe(state.textures[0], d) || d.width != d.height || (d.width != 128 && d.width != 64)) return false;
    uint64_t hash = gpu::Hash(kernel::HostPtr(d.data), gpu::LevelSize(d, 0));
    if (hash == kSplash) return effects::g_rain_splashes;
    if (hash != kSheet) return false;
    for (size_t i = 0; i < vertices->size(); i += kVertex)
        g_now.amount = std::max(g_now.amount, float((*vertices)[i + 3] >> 24) / 255 / kSheetAlpha);
    return effects::g_rain_drops;
}

void Send() {
    if (!g_now.open) return;
    g_now.open = false;
    if (g_now.amount <= 0.01f) return;
    if (!city_shape::Covered(g_last_place)) g_fell = std::min(g_now.amount, 1.0f) * weather::Falls();
    g_now.values.air.amount = std::min(g_now.amount, 1.0f);
    d3d::Post(scene::kRain, reinterpret_cast<const float*>(&g_now.values), kFloats);
}

float Fell() { return std::exchange(g_fell, 0.0f); }

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    if (count != kFloats) return;
    Constants c;
    std::memcpy(&c, values, sizeof(c));
    gpu::TargetBase* picture = nullptr;
    gpu::PassInfo pass{.hlsl = kHlsl, .constants = &c, .bytes = sizeof(c), .blend = gpu::PassBlend::Add};
    pass.in[0] = air::Fit(context, state, c.air, picture, pass.rect);
    if (!pass.in[0]) return;
    pass.in[2] = city_shape::Tops(context, c.cover);
    if (c.splashes > 0) {
        gpu::Picture* road = wet_road::Road();
        if (road && road->w == picture->w && road->h == picture->h) pass.in[1] = road;
        pass.ps = "splash";
        context.RunPass(pass, *picture);
        pass.in[1] = nullptr;
    }
    if (c.drops > 0) {
        pass.vs = "place_drop";
        pass.ps = "drop";
        pass.vertices = kDrops * 6;
        context.RunPass(pass, *picture);
    }
}

}  // namespace rain
