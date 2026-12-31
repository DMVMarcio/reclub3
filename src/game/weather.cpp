// How rain comes and goes. How hard it rains is a noise of the time of the day the computer has, so those who play
// together see the same shower, and what is wet follows from it.
#include "game/weather.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "common/effects.h"
#include "game/net_session.h"

using namespace kernel;

namespace {

constexpr uint32_t kCityMade = 0x50715C;  // anew by each load
constexpr uint32_t kRain = 0x563ACC;      // the game's splashes and its sound of rain
constexpr uint32_t kRains = 0x14C8;       // byte: they are drawn
constexpr uint32_t kWeather = 0x8;        // of the race or city being played

// of the noise, from where it rains and where it does so at its hardest: most of a rainy night, a third of a cloudy one
struct Range {
    float from, to;
};
constexpr Range kRanges[weather::kKinds] = {{2, 3}, {0.52f, 0.70f}, {0.38f, 0.56f}};

constexpr float kLongWave = 210, kShortWave = 67, kGusts = 13;  // seconds between two values of the noise
constexpr float kSoaks = 40, kDries = 130;                      // seconds, of the ground
constexpr float kCarSoaks = 12, kCarDries = 70;
constexpr float kDrizzle = 0.06f;  // less than this wets nothing more
constexpr float kSkyTakes = 14, kSpotsTake = 5;
constexpr float kShowersSky = 0.55f;  // how far a cloudy sky goes to a rainy one: the city was lit for the first
constexpr int kBefore = 600;          // seconds before a city is loaded, whose rain is still on its streets

struct State {
    float falls = 0, ground = 0, cars = 0, sky = 0, spots = 0;
};
State g_now;
double g_clock = 0;
float g_seconds = 0;
uint32_t g_city = 0;
weather::Kind g_kind = weather::kClear;
bool g_sounds = false;  // the game's rain was made for a cloudy night too

bool Snows() {
    constexpr uint32_t kDetroit = 2;
    const uint32_t config = R32(net_session::kGameConfig);
    return config && R32(config + net_session::kCity) == kDetroit;
}

float Random(int64_t cell, uint64_t seed) {
    uint64_t n = uint64_t(cell) * 0x9E3779B97F4A7C15 ^ seed * 0xD6E8FEB86659FD93;
    n = (n ^ (n >> 32)) * 0xD6E8FEB86659FD93;
    return float((n ^ (n >> 32)) & 0xFFFFFF) / 16777215;
}

float Noise(double at, uint64_t seed) {
    const double cell = std::floor(at);
    float t = float(at - cell);
    t = t * t * (3 - 2 * t);
    return std::lerp(Random(int64_t(cell), seed), Random(int64_t(cell) + 1, seed), t);
}

float Smooth(float from, float to, float x) {
    x = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
    return x * x * (3 - 2 * x);
}

float FallsAt(double clock, weather::Kind kind) {
    const float n = 0.65f * Noise(clock / kLongWave, 1) + 0.35f * Noise(clock / kShortWave, 2);
    return Smooth(kRanges[kind].from, kRanges[kind].to, n) * (0.75f + 0.25f * Noise(clock / kGusts, 3));
}

void Go(State& s, float falls, float passed) {
    auto wet = [&](float& what, float soaks, float dries) {
        const float by = falls > kDrizzle ? falls / soaks : -1 / dries;
        what = std::clamp(what + by * passed, 0.0f, 1.0f);
    };
    auto ease = [&](float& what, float to, float takes) { what += (to - what) * (1 - std::exp(-passed / takes)); };
    s.falls = falls;
    wet(s.ground, kSoaks, kDries);
    wet(s.cars, kCarSoaks, kCarDries);
    ease(s.sky, Smooth(0, 0.5f, falls), kSkyTakes);
    ease(s.spots, falls > kDrizzle ? 1.0f : 0.0f, kSpotsTake);
}

// for tests, MC3_SHOWER="<falls> <ground> <spots>" keeps these, and "at <seconds> <speed>" says how the clock goes
struct Test {
    float falls = -1, ground = 0, spots = 0;
    double at = -1, speed = 1;
};
const Test& Asked() {
    static const Test test = [] {
        Test t;
        const char* text = std::getenv("MC3_SHOWER");
        if (text && std::sscanf(text, "at %lf %lf", &t.at, &t.speed) != 2)
            std::sscanf(text, "%f %f %f", &t.falls, &t.ground, &t.spots);
        return t;
    }();
    return test;
}

void Settle(weather::Kind kind) {
    using namespace std::chrono;
    g_clock = Asked().at >= 0 ? Asked().at : duration<double>(system_clock::now().time_since_epoch()).count();
    g_now = {};
    for (int i = kBefore; i > 0; i--) Go(g_now, FallsAt(g_clock - i, kind), 1);
}

const State& Now() {
    static State still;
    if (weather::Changes()) return g_now;
    const float rains = weather::Now() == weather::kRainy ? 1.0f : 0.0f;
    still = {rains, rains, rains, rains, 0};
    return still;
}

}  // namespace

namespace weather {

// Where it snows, the flakes are the game's own and go on. Showers of a cloudy night have no sheets of the game's own: the drops are ours
bool Changes() {
    if (!effects::g_changing_rain || !effects::g_rain || !effects::g_rain_drops) return false;
    const Kind kind = Now();
    return (kind == kRainy || kind == kCloudy) && !Snows();
}

void Step() {
    const Kind kind = Now();
    const uint32_t city = R32(kCityMade);
    const float seconds = Seconds(), passed = seconds - g_seconds;
    g_seconds = seconds;
    if (city != g_city || kind != g_kind || passed < 0 || passed > 2) {
        g_city = city;
        g_kind = kind;
        Settle(kind);
    } else if (passed > 0) {
        const float went = passed * float(Asked().speed);
        g_clock += went;
        Go(g_now, FallsAt(g_clock, kind), went);
    }
    if (Asked().falls >= 0) {
        const float f = Asked().falls, g = Asked().ground;
        g_now = {f, g, std::max(f, g), Smooth(0, 0.5f, f), Asked().spots};
    }
    if (const uint32_t rain = R32(kRain); rain && (kind == kRainy || g_sounds))
        G<uint8_t>(rain + kRains) = Falls() > 0.01f;
}

float Falls() { return ::Now().falls; }
float Ground() { return ::Now().ground; }
float Cars() { return ::Now().cars; }
float Spots() { return ::Now().spots; }

float Of(const float (&values)[kKinds]) {
    const Kind kind = Now();
    if (!Changes()) return values[kind];
    return std::lerp(values[kCloudy], values[kRainy], g_now.sky * (kind == kCloudy ? kShowersSky : 1));
}

}  // namespace weather

// The game makes its splashes and its sound of rain for a rainy city alone, and showers need them in a cloudy one: true
// to make them, without the sheets of falling rain that go first
bool ShowersToCome(X86Context&, uint8_t*) {
    g_sounds = weather::Changes() && weather::Now() == weather::kCloudy;
    return g_sounds;
}

// thiscall()
X86_EXTERN_FUNC(__imp__sub_003350F0);
X86_FUNC(sub_003350F0) {
    const uint32_t kind = R32(net_session::kGameConfig) + kWeather;
    if (g_sounds) W32(kind, weather::kRainy);
    __imp__sub_003350F0(ctx, base);
    if (g_sounds) W32(kind, weather::kCloudy);
}

// the sound of rain is about to be given its volume, on the stack: less under a roof, by the game
void RainVolume(X86Context& ctx, uint8_t*) { G<float>(ctx.esp) *= std::sqrt(weather::Falls()); }
