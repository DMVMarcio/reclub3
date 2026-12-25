#include "launcher/profiles.h"

#include <algorithm>
#include <array>
#include <vector>

#include "app/app.h"
#include "common/draw_distance.h"
#include "common/effects.h"
#include "common/frame_rate.h"
#include "common/free_camera.h"
#include "common/hud.h"
#include "common/launcher_setting.h"
#include "common/picture_shape.h"
#include "common/ray_tracing.h"
#include "common/upscaling.h"
#include "launcher/hardware.h"

namespace launcher::profiles {

namespace {

constexpr unsigned O = 1 << kOriginal, L = 1 << kLight, B = 1 << kBalanced, C = 1 << kComplete, U = 1 << kUltra;
constexpr unsigned kAll = O | L | B | C | U;

struct Flag {
    bool* flag;
    unsigned on;  // the profiles that have it
};
const Flag kFlags[] = {
    // the game's own
    {&effects::g_glow, kAll},
    {&effects::g_speed_blur, kAll},
    {&effects::g_light_trails, kAll},
    {&effects::g_light_glows, kAll},
    {&effects::g_sun_glare, kAll},
    {&effects::g_road_reflections, kAll},
    {&effects::g_car_reflections, kAll},
    {&effects::g_headlights, kAll},
    {&effects::g_haze, kAll},
    {&effects::g_particles, kAll},
    {&effects::g_rain, kAll},
    {&effects::g_shadows, kAll},
    // the port's
    {&effects::g_car_shadows, L | B | C | U},
    {&effects::g_soft_car_reflections, L | B | C | U},
    {&effects::g_distance_fog, L | B | C | U},
    {&effects::g_ambient_occlusion, B | C | U},
    {&effects::g_sharp_reflections, B | C | U},
    {&effects::g_city_lights, B | C | U},
    {&effects::g_headlight_shadows, C | U},
    {&effects::g_lamp_shadows, C | U},
    {&ray_tracing::g_shadows, U},
    {&ray_tracing::g_occlusion, U},
    {&ray_tracing::g_road_reflections, U},
    {&ray_tracing::g_car_reflections, U},
    {&free_camera::g_enabled, L | B | C | U},
};

struct Number {
    uint32_t* value;
    std::array<uint32_t, kReady> at;
};
const std::vector<Number>& Numbers() {
    static const std::vector<Number> numbers = {{&app::Get().msaa, {0, 0, 2, 4, 0}},
                                                {&app::Get().aniso, {0, 4, 8, 16, 16}},
                                                {&app::Get().render_percent, {100, 100, 100, 100, 100}},
                                                {&draw_distance::g_percent, {100, 100, 200, 200, 300}}};
    return numbers;
}

// The shape of the picture and of the race's display: only the original has them as the console did. The others leave
// them to the player, and turn them on again on the way back from it
bool* const kScreen[] = {&hud::g_keep_shape,          &hud::g_sharp,
                         &hud::g_notice_at_edge,      &hud::g_map_aligned,
                         &picture_shape::g_ultrawide, &picture_shape::g_fill};

uint32_t BestUpscaling() {
    using namespace upscaling;
    return g_available[kDlss] ? kDlss : g_available[kFsr3] ? kFsr3 : kFsr1;
}

bool UpscalingFits(Profile p) {
    using namespace upscaling;
    if (p == kUltra) return Usable() == BestUpscaling() && g_quality == 1;
    if (p == kLight) return Usable() == kFsr1 && g_quality == 1;
    return Usable() == kOff;
}

bool Fits(Profile p) {
    unsigned bit = 1u << p;
    bool original = p == kOriginal;
    return std::ranges::all_of(kFlags, [&](const Flag& f) { return *f.flag == bool(f.on & bit); }) &&
           std::ranges::all_of(Numbers(), [&](const Number& n) { return *n.value == n.at[p]; }) && UpscalingFits(p) &&
           frame_rate::g_console == original &&
           (!original || std::ranges::none_of(kScreen, [](bool* on) { return *on; })) &&
           (p != kUltra || ray_tracing::g_available);
}

// Everything a profile changes, for the way back to the player's own. New flags go to the end of kFlags, so that what
// is already in someone's settings file keeps its meaning
constexpr uint32_t kThere = 1u << 31;

void Keep() {
    static_assert(std::size(kFlags) < 31);
    uint32_t flags = kThere, screen = 0;
    for (size_t i = 0; i < std::size(kFlags); i++) flags |= uint32_t(*kFlags[i].flag) << i;
    for (size_t i = 0; i < std::size(kScreen); i++) screen |= uint32_t(*kScreen[i]) << i;
    const app::Settings& s = app::Get();
    g_custom_flags = flags;
    g_custom_picture = (s.msaa & 0xFF) | (s.aniso & 0xFF) << 8 | (s.render_percent & 0xFFFF) << 16;
    g_custom_rest = (draw_distance::g_percent & 0xFFF) | (upscaling::g_method & 0xF) << 12 |
                    (upscaling::g_quality & 0xF) << 16 | (uint32_t(s.renderer) & 0xF) << 20 | screen << 24 |
                    uint32_t(frame_rate::g_console) << 30;
}

void PutBack() {
    for (size_t i = 0; i < std::size(kFlags); i++) *kFlags[i].flag = g_custom_flags >> i & 1;
    for (size_t i = 0; i < std::size(kScreen); i++) *kScreen[i] = g_custom_rest >> (24 + i) & 1;
    app::Settings& s = app::Get();
    s.msaa = g_custom_picture & 0xFF;
    s.aniso = g_custom_picture >> 8 & 0xFF;
    s.render_percent = g_custom_picture >> 16;
    draw_distance::g_percent = g_custom_rest & 0xFFF;
    upscaling::g_method = g_custom_rest >> 12 & 0xF;
    upscaling::g_quality = g_custom_rest >> 16 & 0xF;
    s.renderer = app::Renderer(g_custom_rest >> 20 & 0xF);
    frame_rate::g_console = g_custom_rest >> 30 & 1;
}

}  // namespace

Profile Now() {
    for (int p = 0; p < kReady; p++)
        if (Fits(Profile(p))) return Profile(p);
    return kCustom;
}

void Choose(Profile p) {
    Profile now = Now();
    if (now == p || !Runs(p)) return;
    if (p == kCustom) {
        if (HasCustom()) PutBack();
        app::Save();
        return;
    }
    if (now == kCustom) Keep();
    for (const Flag& f : kFlags) *f.flag = f.on >> p & 1;
    for (const Number& n : Numbers()) *n.value = n.at[p];
    if (p == kOriginal || now == kOriginal)
        for (bool* on : kScreen) *on = p != kOriginal;
    frame_rate::g_console = p == kOriginal;
    if (p == kUltra) {  // it needs what only this renderer has
        app::Get().renderer = app::Renderer::D3D12;
        hardware::Offer();
    }
    upscaling::g_method = p == kUltra ? BestUpscaling() : p == kLight ? upscaling::kFsr1 : upscaling::kOff;
    if (upscaling::g_method) upscaling::g_quality = 1;
    app::Save();
}

bool HasCustom() { return g_custom_flags & kThere; }

bool Runs(Profile p) { return p != kUltra || hardware::Get().rays; }

// by the memory of the card, the one number that tells its class and age well enough to start from
Profile Recommended() {
    const hardware::Card& card = hardware::Get();
    if (card.rays && card.memory > 9.5f) return kUltra;
    if (card.memory > 5.5f) return kComplete;
    return card.memory > 2.9f ? kBalanced : kLight;
}

float Weight(Profile p) {
    constexpr float kWeights[] = {0.12f, 0.24f, 0.45f, 0.66f, 0.95f};
    return p < kReady ? kWeights[p] : 0.5f;
}

}  // namespace launcher::profiles
