#include "menu/option_list.h"

#include <algorithm>
#include <atomic>
#include <iterator>
#include <span>
#include <string_view>

#include "app/app.h"
#include "app/panel.h"
#include "common/draw_distance.h"
#include "common/effects.h"
#include "common/frame_rate.h"
#include "common/free_camera.h"
#include "common/garage_limits.h"
#include "common/hud.h"
#include "common/language.h"
#include "common/launcher_setting.h"
#include "common/party.h"
#include "common/picture_look.h"
#include "common/picture_shape.h"
#include "common/quick_menus.h"
#include "common/ray_tracing.h"
#include "common/sandbox.h"
#include "common/frame_generation.h"
#include "common/upscaling.h"
#include "common/volume.h"
#include "gpu/render_hooks.h"
#include "input/keyboard.h"
#include "input/pad_signs.h"
#include "input/pointer.h"
#include "input/typing.h"
#include "menu/fine_letters.h"
#include "menu/fine_pictures.h"
#include "menu/overlay.h"

namespace option_list {

namespace {

struct LanguageName {
    uint32_t id;
    const char* name;
};
// what there is to choose: elsewhere Vulkan draws, and the window takes no HDR
#ifdef _WIN32
constexpr bool kRenderers = true, kHdr = true;
#else
constexpr bool kRenderers = false, kHdr = false;
#endif

constexpr LanguageName kLanguages[] = {{language::English, "ENGLISH"}, {language::Spanish, "SPANISH"},
                                       {language::French, "FRENCH"},   {language::German, "GERMAN"},
                                       {language::Italian, "ITALIAN"}, {language::Portuguese, "PORTUGUESE"}};

Option Language() {
    auto known = std::ranges::find(kLanguages, language::g_setting, &LanguageName::id);
    int at = known == std::end(kLanguages) ? 0 : int(known - std::begin(kLanguages));
    return {"LANGUAGE", kLanguages[at].name,
            [at](int step) {
                language::g_setting = kLanguages[app::panel::Wrap(at, step, int(std::size(kLanguages)))].id;
                app::Save();
            },
            language::Changed()};
}

Option Steering() {
    return {"KEY STEERING", keyboard::GradualSteering() ? "GRADUAL" : "IMMEDIATE", [](int) {
                keyboard::SetGradualSteering(!keyboard::GradualSteering());
                app::Save();
            }};
}

// a percentage among those to choose from
Option Percent(const char* label, uint32_t& percent, std::span<const uint32_t> choices) {
    return {label, std::to_string(percent) + "%", [&percent, choices](int step) {
                int at = int(std::ranges::lower_bound(choices, percent) - choices.begin());
                percent = choices[size_t(app::panel::Wrap(at, step, int(choices.size())))];
                app::Save();
            }};
}

Option Volume(const char* label, int percent, int step, std::function<void(int)> give) {
    auto set = [give](int to, bool done) {
        give(to);
        if (done) app::Save();
    };
    return {.label = label,
            .value = std::to_string(percent) + "%",
            .step = [=](int way) { set(std::clamp(percent + way * step, 0, 100), true); },
            .slide = {percent, step, set}};
}

Option OwnVolume(const char* label, volume::Own own) {
    return Volume(label, int(volume::Shown(own)), int(volume::kOwnStep),
                  [own](int to) { volume::g_own[own] = uint32_t(to); });
}

// nits of the display, 0 for what Windows tells of it
Option Nits(const char* label, uint32_t& nits, std::span<const uint32_t> choices) {
    return {label, nits ? std::to_string(nits) + " nits" : "AUTOMATIC", [&nits, choices](int step) {
                int at = int(std::ranges::lower_bound(choices, nits) - choices.begin());
                nits = choices[size_t(app::panel::Wrap(at, step, int(choices.size())))];
                app::Save();
            }};
}

void AddHdr(std::vector<Option>& out) {
    static constexpr uint32_t kPeaks[] = {0, 300, 400, 500, 600, 700, 800, 1000, 1200, 1500, 2000, 3000, 4000};
    static constexpr uint32_t kWhites[] = {0, 80, 100, 120, 140, 160, 180, 200, 220, 250, 280, 320, 360, 400, 500};
    static constexpr uint32_t kHighlights[] = {0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100};
    if (!kHdr || !app::Get().hdr_output || !(g_no_renderer || gpu::HdrOn())) return;
    out.push_back(Nits("HDR PEAK BRIGHTNESS", gpu::g_hdr_taste.peak, kPeaks));
    out.push_back(Nits("HDR WHITE LEVEL", gpu::g_hdr_taste.white, kWhites));
    out.push_back(Percent("HDR HIGHLIGHTS", gpu::g_hdr_taste.highlights, kHighlights));
}

// "FSR 3" when the renderer or the graphics card in use does not have it is left out, not shown and refused
Option Upscaling() {
    constexpr const char* kNames[] = {"OFF", "FSR 1", "FSR 3", "DLSS"};
    return {"UPSCALING", kNames[upscaling::Usable()],
            [](int step) {
                using namespace upscaling;
                uint32_t at = Usable();
                do at = uint32_t(app::panel::Wrap(int(at), step, int(kMethods)));
                while (!g_available[at]);
                g_method = at;
                app::Save();
            },
            false, true};
}

Option UpscalingQuality() {
    using namespace upscaling;
    uint32_t at = std::min(g_quality, uint32_t(std::size(kQualities)) - 1);
    return {"UPSCALING QUALITY", kQualities[at], [at](int step) {
                g_quality = uint32_t(app::panel::Wrap(int(at), step, int(std::size(kQualities))));
                app::Save();
            }};
}

Option FrameGeneration() {
    using namespace frame_generation;
    return {"FRAME GENERATION", kNames[Usable()],
            [](int step) {
                g_mode = uint32_t(app::panel::Wrap(int(Usable()), step, int(kModes)));
                app::Save();
            },
            false, true};
}

Option FrameMethod() {
    using namespace frame_generation;
    return {"FRAME GENERATION METHOD", kMethodNames[UsableMethod()], [](int step) {
                g_method = uint32_t(app::panel::Wrap(int(UsableMethod()), step, int(kMethods)));
                app::Save();
            }};
}

// what the game's own rate becomes
Option FramePictures() {
    using namespace frame_generation;
    const uint32_t now = Pictures();
    return {"FRAME MULTIPLIER", MultiplierName(), [now](int step) {
                g_pictures = Least() + uint32_t(app::panel::Wrap(int(now - Least()), step, int(Most() - Least() + 1)));
                app::Save();
            }};
}

Option Overlay() {
    constexpr const char* kNames[overlay::kLevels] = {"OFF", "FPS", "DETAILED", "PROFILER"};
    uint32_t at = std::min(overlay::g_level, uint32_t(overlay::kLevels) - 1);
    return {"OVERLAY", kNames[at],
            [at](int step) {
                overlay::g_level = uint32_t(app::panel::Wrap(int(at), step, int(overlay::kLevels)));
                app::Save();
            },
            false, true};
}

Option ButtonSigns() {
    constexpr const char* kNames[pad_signs::kSettings] = {"AUTOMATIC", "XBOX", "PLAYSTATION"};
    uint32_t at = std::min(pad_signs::g_setting, uint32_t(pad_signs::kSettings) - 1);
    return {"BUTTON ICONS", kNames[at], [at](int step) {
                pad_signs::g_setting = uint32_t(app::panel::Wrap(int(at), step, int(pad_signs::kSettings)));
                app::Save();
            }};
}

Option Pictures() {
    static constexpr const char* kNames[] = {"OFF", "NO PHOTOS", "ON"};
    int at = fine_pictures::g_on ? 1 + int(fine_pictures::g_photos) : 0;
    return {"SHARP PICTURES", kNames[at],
            [at](int step) {
                int next = app::panel::Wrap(at, step, int(std::size(kNames)));
                fine_pictures::g_on = next > 0;
                fine_pictures::g_photos = next != 1;
                app::Save();
            },
            false, true};
}

Option ColourStyle() {
    using namespace picture_look;
    uint32_t at = std::min(g_style, uint32_t(kStyles) - 1);
    return {"COLOUR STYLE", kStyleNames[at], [at](int step) {
                g_style = uint32_t(app::panel::Wrap(int(at), step, int(kStyles)));
                app::Save();
            }};
}

// one that is on or off, and changes at once
Option Switch(const char* label, bool& on, const char* yes = "ON", const char* no = "OFF") {
    return {label, on ? yes : no, [&on](int) {
                on = !on;
                app::Save();
            }};
}

// the same for one that is told to the game's thread, and is not kept
Option Switch(const char* label, std::atomic<bool>& on) {
    return {label, on ? "ON" : "OFF", [&on](int) { on = !on; }};
}

Option TrafficLimit() {
    uint32_t& cap = party::g_traffic_cap;
    return {"TRAFFIC LIMIT", std::to_string(cap), [&cap](int step) {
                const std::span choices = party::kTrafficCaps;
                int at = int(std::ranges::lower_bound(choices, cap) - choices.begin());
                cap = choices[size_t(app::panel::Wrap(at, step, int(choices.size())))];
                app::Save();
            }};
}

Option RivalLevel() {
    constexpr const char* kNames[party::kRivalLevels] = {"HOST'S CAR", "SLOWEST CAR", "ALL CARS"};
    const uint32_t at = std::min(party::g_rival_level, uint32_t(party::kRivalLevels) - 1);
    return {"RIVALS BY", kNames[at], [at](int step) {
                party::g_rival_level = uint32_t(app::panel::Wrap(int(at), step, int(party::kRivalLevels)));
                app::Save();
            }};
}

// rows of the F10 panel, by their labels there
void AddPanelRows(std::vector<Option>& out, std::initializer_list<const char*> labels) {
    std::vector<app::panel::MenuRow> all = app::panel::SettingsRows();
    for (const char* label : labels) {
        const std::string_view name = label;
        if ((!kHdr && name == "HDR OUTPUT") || (!kRenderers && name == "RENDERER")) continue;
        auto row = std::ranges::find(all, label, &app::panel::MenuRow::label);
        if (row == all.end()) continue;
        out.push_back({label, row->value, [label](int step) { app::panel::StepSettingsRow(label, step); }});
    }
}

}  // namespace

std::vector<Option> List(Page page) {
    std::vector<Option> out;
    switch (page) {
        case Page::Video:
            AddPanelRows(out,
                         {"MONITOR", "DISPLAY MODE", "RESOLUTION", "VERTICAL SYNC", "MAX FRAME RATE", "HDR OUTPUT"});
            AddHdr(out);
            out.push_back(Switch("ULTRAWIDE", picture_shape::g_ultrawide));
            out.back().restart = picture_shape::Changed();
            out.push_back(Switch("FILL WINDOW", picture_shape::g_fill));
            out.push_back(Switch("CONSOLE TIMING", frame_rate::g_console));
            break;
        case Page::Graphics:
            AddPanelRows(out, {"RENDER RESOLUTION", "MSAA", "ANISOTROPIC FILTERING", "TEXTURE REPLACEMENT",
                               "COLOUR BLIND MODE", "RENDERER"});
            out.push_back(Upscaling());
            if (upscaling::Usable() != upscaling::kOff) out.push_back(UpscalingQuality());
            if (frame_generation::g_available) out.push_back(FrameGeneration());
            if (frame_generation::Usable() != frame_generation::kOff) {
                if (frame_generation::g_dlss) out.push_back(FrameMethod());
                if (frame_generation::Least() < frame_generation::Most()) out.push_back(FramePictures());
            }
            out.push_back(Percent("DRAW DISTANCE", draw_distance::g_percent, draw_distance::kChoices));
            out.push_back(Percent("CAR DETAIL", draw_distance::g_car_percent, draw_distance::kChoices));
            out.push_back(Percent("PEOPLE DISTANCE", draw_distance::g_people_percent, draw_distance::kChoices));
            out.push_back(Pictures());
            break;
        case Page::Light:
            out.push_back(Switch("SOFT CAR SHADOW", effects::g_car_shadows));
            out.push_back(Switch("AMBIENT OCCLUSION", effects::g_ambient_occlusion));
            out.push_back(Switch("SHARP REFLECTIONS", effects::g_sharp_reflections));
            out.push_back(Switch("SOFT CAR REFLECTIONS", effects::g_soft_car_reflections));
            if (effects::g_car_reflections) out.push_back(Switch("CITY ON CARS", effects::g_city_mirror));
            out.push_back(Switch("DYNAMIC LIGHTS", effects::g_city_lights));
            out.push_back(Switch("HEADLIGHT SHADOWS", effects::g_headlight_shadows));
            out.push_back(Switch("LAMP SHADOWS", effects::g_lamp_shadows));
            out.push_back(Switch("DISTANCE FOG", effects::g_distance_fog));
            out.push_back(Switch("LIGHT BEAMS", effects::g_light_beams));
            if (effects::g_light_beams)
                out.push_back(Percent("BEAM STRENGTH", effects::g_light_beams_percent, effects::kBeamStrengths));
            if (effects::g_light_beams) out.push_back(Switch("BEAM SHADOWS", effects::g_beam_shadows));
            out.push_back(Switch("SHARP CAR LAMPS", effects::g_sharp_car_lamps));
            break;
        case Page::Colour:
            out.push_back(Switch("HDR LIGHTING", picture_look::g_hdr));
            out.push_back(Switch("NATURAL GLOW", picture_look::g_natural_glow));
            if (picture_look::g_natural_glow)
                out.push_back(Percent("GLOW STRENGTH", picture_look::g_glow, picture_look::kGlows));
            out.push_back(Switch("BOUNCED LIGHT", effects::g_bounced_light));
            if (effects::g_bounced_light || ray_tracing::Bounce())
                out.push_back(Percent("BOUNCE STRENGTH", effects::g_bounced_light_percent, effects::kBounceStrengths));
            out.push_back(ColourStyle());
            if (picture_look::g_style != picture_look::kOriginal)
                out.push_back(Percent("STYLE STRENGTH", picture_look::g_strength, picture_look::kStrengths));
            out.push_back(Percent("EXPOSURE", picture_look::g_exposure, picture_look::kExposures));
            out.push_back(Switch("SUN AND MOON", effects::g_sun_moon));
            out.push_back(Switch("SKY LIGHT", effects::g_sky_light));
            if (effects::g_sky_light) out.push_back(Switch("SUN SHADOWS", effects::g_sun_shadows));
            out.push_back(Switch("SKY BEAMS", effects::g_sky_beams));
            out.push_back(Switch("SUN RAYS", effects::g_sun_rays));
            break;
        case Page::Surfaces:
            out.push_back(Switch("SURFACE RELIEF", effects::g_surface_relief));
            out.push_back(Switch("REAL DEPTH", effects::g_real_depth));
            if (effects::g_real_depth)
                out.push_back(Percent("DEPTH STRENGTH", effects::g_real_depth_percent, effects::kDepthStrengths));
            out.push_back(Switch("SURFACE DETAIL", effects::g_surface_grain));
            out.push_back(Switch("WORN ASPHALT", effects::g_worn_road));
            out.push_back(Switch("TYRE MARKS", effects::g_tyre_marks));
            out.push_back(Switch("PUDDLES", effects::g_puddles));
            out.push_back(Switch("REALISTIC WATER", effects::g_water));
            out.push_back(Switch("WINDOW DEPTH", effects::g_window_rooms));
            out.push_back(Switch("CAR PAINT", effects::g_car_paint));
            out.push_back(Switch("LIGHTS ON CARS", effects::g_car_shine));
            out.push_back(Switch("CAR DAMAGE", effects::g_car_damage));
            out.push_back(Switch("BROKEN GLASS", effects::g_broken_glass));
            out.push_back(Switch("CAR DIRT", effects::g_car_dirt));
            out.push_back(Switch("STREET STEAM", effects::g_steam));
            out.push_back(Switch("STREET LITTER", effects::g_litter));
            out.push_back(Percent("PEOPLE AMOUNT", draw_distance::g_people_many, draw_distance::kManyChoices));
            out.push_back(Switch("PEOPLE FALL", effects::g_people_falls));
            break;
        case Page::Rays:
            if (!ray_tracing::g_available) break;
            out.push_back(Switch("RAY TRACED SHADOWS", ray_tracing::g_shadows));
            out.push_back(Switch("RAY TRACED OCCLUSION", ray_tracing::g_occlusion));
            out.push_back(Switch("RAY TRACED ROAD", ray_tracing::g_road_reflections));
            out.push_back(Switch("RAY TRACED CARS", ray_tracing::g_car_reflections));
            out.push_back(Switch("RAY TRACED LIGHT", ray_tracing::g_bounce));
            break;
        case Page::Effects:
            out.push_back(Switch("GLOW", effects::g_glow));
            out.push_back(Switch("LIGHT TRAILS", effects::g_light_trails));
            out.push_back(Switch("LIGHT GLOWS", effects::g_light_glows));
            out.push_back(Switch("SUN GLARE", effects::g_sun_glare));
            out.push_back(Switch("ROAD REFLECTIONS", effects::g_road_reflections));
            out.push_back(Switch("CAR REFLECTIONS", effects::g_car_reflections));
            out.push_back(Switch("HEADLIGHTS", effects::g_headlights));
            out.push_back(Switch("HAZE", effects::g_haze));
            out.push_back(Switch("SMOKE AND SPARKS", effects::g_particles));
            if (effects::g_particles) out.push_back(Switch("REALISTIC SMOKE", effects::g_real_smoke));
            if ((effects::g_particles && effects::g_real_smoke) || effects::g_steam)
                out.push_back(Switch("SMOKE SHADOWS", effects::g_smoke_shadows));
            out.push_back(Switch("TRAFFIC SHADOWS", effects::g_shadows));
            out.push_back(Switch("EVENT LIGHTS", effects::g_event_lights));
            out.push_back(Switch("LIVING SIGNS", effects::g_live_signs));
            out.push_back(Switch("BRAKE GLOW", effects::g_brake_glow));
            out.push_back(Switch("EXHAUST HEAT", effects::g_exhaust_heat));
            break;
        case Page::Lens:
            out.push_back(Switch("MOTION BLUR", effects::g_motion_blur));
            if (effects::g_motion_blur) {
                out.push_back(Percent("BLUR STRENGTH", effects::g_motion_blur_percent, effects::kMotionBlurStrengths));
            } else {
                out.push_back(Switch("SPEED BLUR", effects::g_speed_blur));
            }
            out.push_back(Switch("REPLAY FOCUS", effects::g_depth_blur));
            if (effects::g_rain) out.push_back(Switch("LENS DROPS", effects::g_lens_drops));
            out.push_back(Switch("FREE CAMERA", free_camera::g_enabled));
            if (free_camera::g_enabled) {
                out.push_back(Switch("MOUSE CAMERA", free_camera::g_mouse));
                out.push_back(Percent("CAMERA SPEED", free_camera::g_speed, free_camera::kSpeeds));
                out.push_back(Switch("INVERT CAMERA", free_camera::g_invert));
                out.push_back(Switch("STUNT CAMERAS", free_camera::g_stunts));
            }
            break;
        case Page::Weather:
            out.push_back(Switch("RAIN", effects::g_rain));
            if (effects::g_rain) {
                out.push_back(Switch("LIT RAIN", effects::g_rain_drops));
                if (effects::g_rain_drops) out.push_back(Switch("CHANGING RAIN", effects::g_changing_rain));
                out.push_back(Switch("RAIN SPLASHES", effects::g_rain_splashes));
                out.push_back(Switch("WET CARS", effects::g_wet_cars));
            }
            out.push_back(Switch("LIGHTNING", effects::g_lightning));
            out.push_back(Switch("CLOUDS", effects::g_clouds));
            out.push_back(Switch("LOW MIST", effects::g_low_mist));
            out.push_back(Switch("NIGHT SKY", effects::g_night_sky));
            out.push_back(Switch("GRASS", effects::g_grass));
            out.push_back(Switch("VOLUMETRIC FOLIAGE", effects::g_foliage));
            out.push_back(Switch("SWAYING TREES", effects::g_trees));  // in the wind
            break;
        case Page::Display:
            out.push_back(Switch("SPEED UNIT", hud::g_kmh, "KM/H", "MPH"));
            out.push_back(Switch("KEEP SHAPE", hud::g_keep_shape));
            out.push_back(Switch("SHARP DISPLAY", hud::g_sharp));
            out.push_back(Percent("DISPLAY SIZE", hud::g_size, hud::kSizes));
            out.push_back(Percent("DISPLAY MARGIN", hud::g_margin, hud::kMargins));
            out.push_back(Switch("MAP ALIGNED", hud::g_map_aligned));
            out.push_back(Switch("GAUGES", hud::g_gauges));
            out.push_back(Switch("TIME AND POSITION", hud::g_race_info));
            out.push_back(Switch("NOTICE AT EDGE", hud::g_notice_at_edge));
            break;
        case Page::Sound:
            out.push_back(Volume("VOLUME", int(volume::g_whole), 5, [](int to) { volume::g_whole = uint32_t(to); }));
            out.push_back(OwnVolume("MUSIC VOLUME", volume::kMusic));
            out.push_back(OwnVolume("EFFECTS VOLUME", volume::kEffects));
            out.push_back(OwnVolume("CAR VOLUME", volume::kCar));
            out.push_back(OwnVolume("VOICE VOLUME", volume::kVoices));
            break;
        case Page::General:
            AddPanelRows(out, {"AUDIO MODE", "PAUSE ON FOCUS LOSS"});
            out.push_back(Overlay());
            out.push_back(Switch("QUICK MENUS", quick_menus::g_enabled));
            out.push_back(Switch("MENU MOUSE", pointer::g_in_menus));
            out.push_back(ButtonSigns());
            out.push_back(Switch("SHARP BUTTON ICONS", pad_signs::g_sharp));
            out.push_back(Switch("SHARP TEXT", fine_letters::g_on));
            out.push_back(Steering());
            out.push_back(Switch("GARAGE LIMITS", garage_limits::g_beyond));
            out.push_back(Switch("KEYBOARD TYPING", typing::g_enabled));
            out.push_back(Language());
            out.push_back(Switch("LAUNCHER", launcher::g_show));
            break;
        case Page::Multiplayer:
            out.push_back(Switch("CAREER TOGETHER", party::g_career));
            out.push_back(RivalLevel());
            out.push_back(Switch("STREET GARAGES", party::g_street_garage));
            out.push_back(Switch("SHOW NEW CARS", party::g_show_new_cars));
            out.push_back(Switch("PLAYER COLOR", party::g_player_colour));
            out.push_back(Switch("SHARED TRAFFIC", party::g_shared_traffic));
            if (party::g_shared_traffic) out.push_back(TrafficLimit());
            break;
        case Page::Tools:
            out.push_back(Switch("PHOTO CAMERA", free_camera::g_photo_cam));
            out.push_back(Switch("HIDE DISPLAY", free_camera::g_hide_hud));
            // each member's game goes to the garage by itself, and the room follows its own way there
            if (!party::Now().In())
                out.push_back({.label = "GO TO GARAGE",
                               .value = {},
                               .step = [](int) { sandbox::RequestGarage(); },
                               .action = true});
            out.push_back(Switch("UNLOCK ALL", sandbox::g_unlock_all));
            out.push_back({.label = "ADD CASH",
                           .value = {},
                           .step = [](int) { sandbox::RequestCash(1'000'000); },
                           .action = true});
            break;
    }
    return out;
}

}  // namespace option_list
