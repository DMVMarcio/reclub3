// The lights of what happens on the road. The console draws nitro, sparks, neon and the police's lamps as bright pictures
// that light nothing, but for a flat patch under a car with neon. Here each is a light among those of lamps, and so falls
// on the road, walls, cars, smoke and rain as theirs does, but for neon, which stays by the road.
//
// Flames and sparks are many small particles of the game: those near each other make one light, where most of them are
// and as strong as they are many and new.
#include "game/event_lights.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "common/effects.h"
#include "game/city_parts.h"
#include "xdk/hle.h"

using namespace kernel;
using namespace scene;
using city_parts::Read;
using light_sources::Light;

namespace {

// Particles by the system: each has a rule, which says what they are, and a list of them in an array of its own. Cars
// have systems of their own for nitro and share the others
constexpr uint32_t kSystems = 0x4D6308, kFirstSystem = 0x4, kSystemCount = 0x404;
constexpr uint32_t kPlainSystem = 0x44BAA4, kFireSystem = 0x455ECC;  // vtables
constexpr uint32_t kFirst = 0x4, kPool = 0xC, kRule = 0x10, kCount = 0x14;
constexpr uint32_t kParticleSize = 0x2C, kNext = 0x0, kPlace = 0x4, kAge = 0x20;  // its age is 0 to 1
constexpr uint16_t kNone = 0xFFFF;

constexpr uint32_t kCarEffects = 0x50A110;  // holds the rules of cars' particles
struct Flame {
    uint32_t rule;  // where, there
    Vec3 colour;
    float full;  // particles, all new, that make it as bright as it gets
    float reach;
};
constexpr Flame kFlames[] = {
    {0x2C, {1.0f, 0.52f, 0.20f}, 12, 10},  // an engine on fire
    {0x30, {1.0f, 0.70f, 0.38f}, 10, 6},   // its sparks
    {0x38, {1.0f, 0.72f, 0.34f}, 6, 7},    // backfire
    {0x3C, {1.0f, 0.66f, 0.42f}, 10, 9},   // nitro
    {0x40, {1.0f, 0.70f, 0.50f}, 10, 8},   // and as it is let out at a stop
};

// Sparks: a list of pointers to those going
constexpr uint32_t kSparks = 0x4D7320, kSparkCount = 0x4D832C, kMostSparks = 1024;
constexpr uint32_t kSparkAge = 0x4, kSparkLife = 0x8, kSparkPlace = 0x10;
constexpr Flame kSpark = {0, {1.0f, 0.66f, 0.34f}, 22, 7};

constexpr float kTogether = 2.2f;  // metres apart that are one light
constexpr size_t kMostSpots = 6;   // of one kind
constexpr float kBright = 1.7f, kRaised = 0.2f;

// Neon: thiscall(phase, matrix, ...) of an object of each car's
constexpr uint32_t kNeonDrawn = 0x10;  // the phase that lays it on the road
constexpr uint32_t kNeonColour = 0x1C4, kNeonStrength = 0x1D0;
constexpr uint32_t kTubes = 4, kTubeMatrix = 0x4, kMatrixSize = 0x30, kMatrixPlace = 0x24, kTubeStrength = 0x184;
constexpr size_t kMostNeon = 64;  // in a garage no picture of the city takes them
constexpr float kNeonHeight = 0.26f, kNeonInside = 0.12f, kNeonReach = 3.2f, kNeonBright = 3.2f;

// who draws a light bar, by where the call returns; the other two calls are for signs on the road
constexpr uint32_t kTrafficBar = 0x744C0, kCarBar = 0x11FBF6;

struct Spot {
    Vec3 sum = {};
    float weight = 0;
};

std::vector<Light> g_neon;
bool g_bar = false;

void Gather(std::vector<Spot>& spots, const Vec3& place, float weight) {
    if (!(weight > 0)) return;
    for (Spot& spot : spots) {
        Vec3 apart = place - spot.sum * (1 / spot.weight);
        if (Dot(apart, apart) > kTogether * kTogether) continue;
        spot.sum = spot.sum + place * weight;
        spot.weight += weight;
        return;
    }
    if (spots.size() < kMostSpots) spots.push_back({place * weight, weight});
}

void Shine(const std::vector<Spot>& spots, const Flame& like, std::vector<Light>& out) {
    for (const Spot& spot : spots) {
        Vec3 place = spot.sum * (1 / spot.weight);
        // They are at a car's body, and by rays would shine or not as they come out of it from one frame to the next
        place[1] += kRaised;  // or a flame that lies on the road would only graze it
        out.push_back({.place = place,
                       .reach = like.reach,
                       .colour = like.colour * (kBright * std::min(spot.weight / like.full, 1.0f)),
                       .city = 1,
                       .cone = light_sources::kAllAround,
                       .ground = 1,
                       .core = 1.4f,
                       .casts = light_sources::kThrough});
    }
}

void AddFlames(std::vector<Light>& out) {
    uint32_t all = R32(kSystems), effects = R32(kCarEffects);
    if (!all || !effects) return;
    for (uint32_t i = 0, count = std::min(R32(all + kSystemCount), 256u); i < count; i++) {
        uint32_t system = R32(all + kFirstSystem + i * 4), kind = system ? R32(system) : 0;
        if (kind != kPlainSystem && kind != kFireSystem) continue;
        uint32_t rule = R32(system + kRule), first = R32(system + kFirst), pool = R32(system + kPool);
        uint32_t left = G<uint16_t>(system + kCount);
        if (!left || !rule || !first || !pool) continue;
        auto flame = std::ranges::find_if(kFlames, [&](const Flame& f) { return R32(effects + f.rule) == rule; });
        if (flame == std::end(kFlames)) continue;
        std::vector<Spot> spots;
        uint32_t particles = R32(pool);
        for (uint16_t at = G<uint16_t>(first); at != kNone && left; left--) {
            uint32_t particle = particles + at * kParticleSize;
            Gather(spots, Read(particle + kPlace), 1 - G<float>(particle + kAge));
            at = G<uint16_t>(particle + kNext);
        }
        Shine(spots, *flame, out);
    }
}

void AddSparks(std::vector<Light>& out) {
    std::vector<Spot> spots;
    for (uint32_t i = 0, count = std::min(R32(kSparkCount), kMostSparks); i < count; i++) {
        uint32_t spark = R32(kSparks + i * 4);
        Gather(spots, Read(spark + kSparkPlace), 1 - G<float>(spark + kSparkAge) / G<float>(spark + kSparkLife));
    }
    Shine(spots, kSpark, out);
}

void AddNeon(uint32_t neon) {
    // a car just made has none of this set yet
    float strength = G<float>(neon + kNeonStrength);
    if (!(strength > 0 && strength <= 1)) return;
    Vec3 middle = {};
    std::array<Vec3, kTubes> tubes;
    for (uint32_t i = 0; i < kTubes; i++) {
        tubes[i] = Read(neon + kTubeMatrix + i * kMatrixSize + kMatrixPlace);
        middle = middle + tubes[i] * (1.0f / kTubes);
    }
    for (uint32_t i = 0; i < kTubes; i++) {
        const float lit = strength * std::clamp(G<float>(neon + kTubeStrength + i * 4), 0.0f, 1.0f);
        if (!(lit > 0.02f)) continue;
        Vec3 place = tubes[i] + (middle - tubes[i]) * kNeonInside;
        place[1] = tubes[i][1] + kNeonHeight;
        // Under a lowered car its skirts would keep all of it from the road, as rays find them, where the console's
        // comes out from under them
        g_neon.push_back({.place = place,
                          .reach = kNeonReach,
                          .colour = Read(neon + kNeonColour) * (lit * kNeonBright),
                          .city = 1,
                          .cone = light_sources::kAllAround,
                          .ground = 1,
                          .core = 0.8f,
                          // The tyres' smoke rises right beside the tubes, and would turn all their colour and
                          // back with each pulse. The console's takes none of it
                          .casts = light_sources::kLow});
    }
}

}  // namespace

X86_EXTERN_FUNC(__imp__sub_000FA5A0);
X86_FUNC(sub_000FA5A0) {
    if (event_lights::Wanted() && g_neon.size() < kMostNeon && R32(ctx.esp + 4) == kNeonDrawn) AddNeon(ctx.ecx);
    __imp__sub_000FA5A0(ctx, base);
}

// a lamp that turns, thiscall of nine
X86_EXTERN_FUNC(__imp__sub_00097250);
X86_FUNC(sub_00097250) {
    uint32_t from = R32(ctx.esp);
    g_bar = from == kTrafficBar || from == kCarBar;
    __imp__sub_00097250(ctx, base);
    g_bar = false;
}

namespace event_lights {

bool Wanted() { return effects::g_event_lights; }

void Add(std::vector<Light>& out) {
    std::vector<Light> neon = std::exchange(g_neon, {});
    if (!Wanted()) return;
    out.insert(out.end(), neon.begin(), neon.end());
    AddFlames(out);
    AddSparks(out);
}

bool IsLightBar() { return g_bar; }

Light LightBar(const Vec3& place, const Vec3& direction, const Vec3& colour) {
    return {.place = place,
            .reach = 26,
            .colour = colour * 2.4f,
            .city = 1,
            .direction = direction,
            .cone = 0.35f,
            .ground = 1,
            .core = 4};
}

}  // namespace event_lights
