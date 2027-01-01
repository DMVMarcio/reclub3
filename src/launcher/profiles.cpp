#include "launcher/profiles.h"

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

#include "app/app.h"
#include "common/draw_distance.h"
#include "common/effects.h"
#include "common/frame_rate.h"
#include "common/free_camera.h"
#include "common/hud.h"
#include "common/picture_look.h"
#include "common/picture_shape.h"
#include "common/ray_tracing.h"
#include "common/upscaling.h"
#include "input/pad_signs.h"
#include "launcher/hardware.h"
#include "launcher/own_profiles.h"
#include "menu/fine_letters.h"
#include "menu/fine_pictures.h"

using launcher::own_profiles::Own;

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
    {&effects::g_light_trails, O},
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
    {&effects::g_light_beams, B | C | U},
    {&effects::g_beam_shadows, C | U},
    {&effects::g_real_smoke, B | C | U},
    {&effects::g_smoke_shadows, B | C | U},
    {&effects::g_motion_blur, B | C | U},
    {&effects::g_depth_blur, 0},
    {&effects::g_lens_drops, C | U},
    {&effects::g_rain_drops, B | C | U},
    {&effects::g_changing_rain, B | C | U},
    {&effects::g_rain_splashes, B | C | U},
    {&effects::g_wet_cars, B | C | U},
    {&effects::g_bounced_light, B | C | U},
    {&effects::g_sharp_car_lamps, L | B | C | U},
    {&effects::g_ambient_occlusion, B | C | U},
    {&effects::g_sharp_reflections, B | C | U},
    {&effects::g_city_lights, B | C | U},
    {&effects::g_surface_relief, B | C | U},
    {&effects::g_real_depth, C | U},
    {&effects::g_surface_grain, B | C | U},
    {&effects::g_puddles, B | C | U},
    {&effects::g_water, B | C | U},
    {&effects::g_worn_road, B | C | U},
    {&effects::g_window_rooms, B | C | U},
    {&effects::g_event_lights, B | C | U},
    {&effects::g_live_signs, B | C | U},
    {&effects::g_clouds, B | C | U},
    {&effects::g_sun_moon, B | C | U},
    {&effects::g_sky_light, B | C | U},
    {&effects::g_sun_shadows, B | C | U},
    {&effects::g_city_mirror, B | C | U},
    {&effects::g_sky_beams, B | C | U},
    {&effects::g_sun_rays, B | C | U},
    {&effects::g_low_mist, B | C | U},
    {&effects::g_night_sky, B | C | U},
    {&effects::g_steam, B | C | U},
    {&effects::g_litter, B | C | U},
    {&effects::g_grass, B | C | U},
    {&effects::g_foliage, C | U},
    {&effects::g_trees, L | B | C | U},
    {&effects::g_lightning, B | C | U},
    {&effects::g_car_paint, B | C | U},
    {&effects::g_car_shine, B | C | U},
    {&effects::g_car_damage, B | C | U},
    {&effects::g_broken_glass, B | C | U},
    {&effects::g_brake_glow, B | C | U},
    {&effects::g_car_dirt, B | C | U},
    {&effects::g_exhaust_heat, B | C | U},
    {&effects::g_tyre_marks, B | C | U},
    {&picture_look::g_hdr, B | C | U},
    {&picture_look::g_natural_glow, B | C | U},
    {&effects::g_headlight_shadows, C | U},
    {&effects::g_lamp_shadows, C | U},
    {&ray_tracing::g_shadows, U},
    {&ray_tracing::g_occlusion, U},
    {&ray_tracing::g_road_reflections, U},
    {&ray_tracing::g_car_reflections, U},
    {&ray_tracing::g_bounce, U},
    {&effects::g_people_falls, L | B | C | U},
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
                                                {&picture_look::g_style, {0, 1, 1, 1, 1}},
                                                {&picture_look::g_exposure, {100, 100, 100, 100, 100}},
                                                {&draw_distance::g_percent, {100, 100, 200, 200, 300}},
                                                {&draw_distance::g_car_percent, {100, 150, 300, 300, 400}},
                                                {&draw_distance::g_people_percent, {100, 150, 300, 300, 400}},
                                                {&draw_distance::g_people_many, {100, 100, 150, 200, 200}}};
    return numbers;
}

// The shape of the picture and of the race's display, and the letters and buttons of the menus: only the original has
// them as the console did. The others leave them to the player, and turn them on again on the way back from it
bool* const kScreen[] = {
    &hud::g_keep_shape,          &hud::g_sharp,          &hud::g_notice_at_edge, &hud::g_map_aligned,
    &picture_shape::g_ultrawide, &picture_shape::g_fill, &fine_letters::g_on,    &pad_signs::g_sharp,
    &fine_pictures::g_on};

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
           (!original || std::ranges::none_of(kScreen, [](bool* on) { return *on; })) &&
           (p != kUltra || ray_tracing::g_available);
}

// how much an own profile asks of the computer, by the dearest of what it has
float Estimate(const own_profiles::Values& values) {
    auto of = [&](const char* key) {
        auto found = values.find(key);
        return found == values.end() ? 0.0f : float(found->second);
    };
    constexpr std::pair<const char*, float> kParts[] = {{"ray_shadows", 0.10f},
                                                        {"ray_occlusion", 0.10f},
                                                        {"ray_road_reflections", 0.10f},
                                                        {"ray_car_reflections", 0.10f},
                                                        {"effect_city_lights", 0.07f},
                                                        {"effect_ambient_occlusion", 0.06f},
                                                        {"effect_sharp_reflections", 0.06f},
                                                        {"effect_headlight_shadows", 0.06f},
                                                        {"effect_lamp_shadows", 0.06f},
                                                        {"effect_distance_fog", 0.02f},
                                                        {"ray_bounced_light", 0.10f},
                                                        {"effect_bounced_light", 0.05f},
                                                        {"effect_light_beams", 0.03f},
                                                        {"effect_beam_shadows", 0.02f},
                                                        {"effect_real_smoke", 0.02f},
                                                        {"effect_smoke_shadows", 0.01f},
                                                        {"effect_rain_drops", 0.02f},
                                                        {"effect_motion_blur", 0.03f},
                                                        {"effect_lens_drops", 0.01f},
                                                        {"effect_rain_splashes", 0.02f},
                                                        {"effect_clouds", 0.03f},
                                                        {"effect_sky_light", 0.03f},
                                                        {"effect_sun_shadows", 0.02f},
                                                        {"effect_city_mirror", 0.02f},
                                                        {"effect_sky_beams", 0.02f},
                                                        {"effect_sun_rays", 0.01f},
                                                        {"effect_litter", 0.01f},
                                                        {"effect_low_mist", 0.02f},
                                                        {"effect_grass", 0.02f},
                                                        {"effect_surface_relief", 0.03f},
                                                        {"effect_surface_grain", 0.03f},
                                                        {"effect_real_depth", 0.01f},
                                                        {"effect_water", 0.02f},
                                                        {"effect_car_shine", 0.03f},
                                                        {"hdr_lighting", 0.03f},
                                                        {"natural_glow", 0.03f},
                                                        {"effect_car_shadows", 0.02f},
                                                        {"msaa", 0.02f},
                                                        {"anisotropic_filtering", 0.004f}};
    float sum = 0.12f;
    for (const auto& [key, weight] : kParts) sum += of(key) * weight;
    sum += std::max(of("draw_distance") - 100, 0.0f) * 0.0005f;
    float scale = of("render_percent") / 100;
    if (of("upscaling") > 0) scale *= 0.75f;
    return std::clamp(sum * (0.4f + 0.6f * scale), 0.08f, 1.0f);
}

// a ready profile's picture
void Show(Profile p) {
    bool screen = std::ranges::none_of(kScreen, [](bool* on) { return *on; });  // as the original leaves it
    for (const Flag& f : kFlags) *f.flag = f.on >> p & 1;
    for (const Number& n : Numbers()) *n.value = n.at[p];
    if (p == kOriginal || screen)
        for (bool* on : kScreen) *on = p != kOriginal;
    upscaling::g_method = p == kUltra ? BestUpscaling() : p == kLight ? upscaling::kFsr1 : upscaling::kOff;
    if (upscaling::g_method) upscaling::g_quality = 1;
}

// what the player set by hand and gave no name is not lost to a click: it waits as a profile like the others
void KeepUnsaved() {
    std::vector<Own>& all = own_profiles::All();
    auto kept = std::ranges::find(all, true, &Own::automatic);
    if (kept == all.end()) kept = all.insert(all.end(), Own{.name = "", .automatic = true});
    kept->values = own_profiles::Current();
}

}  // namespace

int Count() { return int(own_profiles::All().size()); }

int Now() {
    if (int own = own_profiles::Active(); own >= 0) return kReady + own;
    for (int p = 0; p < kReady; p++)
        if (Fits(Profile(p))) return p;
    return kNone;
}

void Choose(int id) {
    int now = Now();
    if (now == id || !Runs(id)) return;
    if (now == kNone)
        KeepUnsaved();
    else if (now >= kReady)
        own_profiles::All()[size_t(now - kReady)].values = own_profiles::Current();
    if (id >= kReady) {
        own_profiles::SetActive(id - kReady);
        own_profiles::Apply(own_profiles::All()[size_t(id - kReady)].values);
        hardware::Offer();
        app::Save();
        return;
    }
    own_profiles::SetActive(-1);
    Profile p = Profile(id);
    Show(p);
    frame_rate::g_console = false;  // a choice of its own: every profile runs at the player's frame rate
    if (p == kUltra) {              // it needs what only this renderer has
        app::Get().renderer = app::Renderer::D3D12;
        hardware::Offer();
        upscaling::g_method = BestUpscaling();
    }
    app::Save();
}

void ShowOriginal() {
    const bool camera = free_camera::g_enabled, falls = effects::g_people_falls;
    Show(kOriginal);
    free_camera::g_enabled = camera, effects::g_people_falls = falls;
}

int Create(const std::string& name, uint32_t color) {
    std::vector<Own>& all = own_profiles::All();
    if (int now = Now(); now >= kReady) all[size_t(now - kReady)].values = own_profiles::Current();
    all.push_back({.name = name, .color = color, .values = own_profiles::Current()});
    own_profiles::SetActive(int(all.size()) - 1);
    app::Save();
    return kReady + int(all.size()) - 1;
}

void Remove(int id) {
    std::vector<Own>& all = own_profiles::All();
    int own = id - kReady, active = own_profiles::Active();
    if (own < 0 || own >= int(all.size())) return;
    all.erase(all.begin() + own);
    // the settings stay as they are, with no name if they were this one's
    own_profiles::SetActive(active == own ? -1 : active > own ? active - 1 : active);
    app::Save();
}

bool Runs(int p) { return p != kUltra || hardware::Get().rays; }

// by the memory of the card, the one number that tells its class and age well enough to start from
Profile Recommended() {
    const hardware::Card& card = hardware::Get();
    if (card.rays && card.memory > 9.5f) return kUltra;
    if (card.memory > 5.5f) return kComplete;
    return card.memory > 2.9f ? kBalanced : kLight;
}

float Weight(int id) {
    constexpr float kWeights[] = {0.12f, 0.24f, 0.45f, 0.66f, 0.95f};
    if (id < 0) return 0.5f;
    if (id < kReady) return kWeights[id];
    int own = id - kReady;
    return Estimate(own == own_profiles::Active() ? own_profiles::Current() : own_profiles::All()[size_t(own)].values);
}

}  // namespace launcher::profiles
