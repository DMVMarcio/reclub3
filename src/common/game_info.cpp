#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <imgui.h>

#include "app/app.h"
#include "app/panel.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
#include "common/addon_folders.h"
#include "common/draw_distance.h"
#include "common/effects.h"
#include "common/frame_rate.h"
#include "common/free_camera.h"
#include "common/full_screen.h"
#include "common/hud.h"
#include "common/language.h"
#include "common/launcher_setting.h"
#include "common/mods.h"
#include "common/music/library.h"
#include "common/pcsx2_names.h"
#include "common/picture_look.h"
#include "common/picture_shape.h"
#include "common/quick_menus.h"
#include "common/ray_tracing.h"
#include "common/stance.h"
#include "common/test_volume.h"
#include "common/texture_packs.h"
#include "common/upscaling.h"
#include "core/input.h"
#include "game/menu_keys.h"
#include "game/menu_mouse.h"
#include "game/menus.h"
#include "game/picture_hooks.h"
#include "gpu/texturedumper.h"
#include "input/active_device.h"
#include "input/controller.h"
#include "input/keyboard.h"
#include "input/look.h"
#include "input/pad_mapping.h"
#include "input/pad_signs.h"
#include "input/pointer.h"
#include "input/rebind.h"
#include "input/script.h"
#include "input/typing.h"
#include "launcher/comparison.h"
#include "launcher/launcher.h"
#include "launcher/own_profiles.h"
#include "menu/controls_screen.h"
#include "menu/fine_letters.h"
#include "menu/fine_pictures.h"
#include "menu/overlay.h"
#include "menu/party_panel.h"

namespace {

// each controller by its bindings; the keyboard joins the first one, and what is open on the screen then takes both
void PadHook(int port, input::Pad& pad) {
    if (port == 0) {
        launcher::comparison::Step();
        keyboard::SetPlace(menu_keys::Where());
        script::Press(pad);
        if (rebind::Poll(pad)) {
            pad = input::Pad{.connected = true};
        } else {
            const input::Pad buttons = pad;
            controller::Apply(pad);
            active_device::Seen(buttons, keyboard::Apply(pad));
        }
        menu_mouse::Pad(pad);
        controls_screen::Pad(pad);
        party_panel::Pad(pad);
        if (free_camera::g_photo_cam.load(std::memory_order_relaxed) && !menus::InFront()) {
            // Freeze car controls while flying the detached photo camera.
            pad = input::Pad{.connected = pad.connected, .lx = pad.lx, .ly = pad.ly, .rx = pad.rx, .ry = pad.ry};
        }
    } else {
        controller::Apply(pad);
    }
    app::panel::Pad(port, pad);
    look::Seen(port, pad);
    if (port == 0 && free_camera::g_photo_cam.load(std::memory_order_relaxed) && !menus::InFront()) {
        pad.lx = pad.ly = pad.rx = pad.ry = 0;
    }
}

void LoadTables(const void* settings) {
    keyboard::Load(settings);
    controller::Load(settings);
    pad_mapping::Load(settings);
    launcher::own_profiles::Load(settings);
    addon_folders::Load(settings);
    mods::Load(settings);
    texture_packs::Load(settings);
    music_library::Load(settings);
}

void SaveTables(void* settings) {
    keyboard::Save(settings);
    controller::Save(settings);
    pad_mapping::Save(settings);
    addon_folders::Save(settings);
    mods::Save(settings);
    texture_packs::Save(settings);
    music_library::Save(settings);
    launcher::own_profiles::Save(settings);
}

void DrawUi(double fps) {
    app::panel::Draw(fps);
    controls_screen::Draw();
    overlay::Draw();
    party_panel::DrawOverlay();
    pointer::SetPanelOpen(party_panel::Open());
}

bool IsInputMessage(uint32_t msg) {
    return (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || (msg >= WM_KEYFIRST && msg <= WM_KEYLAST) ||
           msg == WM_INPUT;
}

bool Message(void* window, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result) {
    const bool party_was_open = party_panel::Open();
    if (party_panel::Message(msg, wp)) {
        const bool now_open = party_panel::Open();
        if (party_was_open != now_open) {
            pointer::SetPanelOpen(now_open);
            pointer::RefreshCursor(window);
        }
        *result = 0;
        return true;
    }
    if (party_panel::Open()) {
        ImGui_ImplWin32_WndProcHandler(static_cast<HWND>(window), msg, wp, lp);
        if (msg == WM_SETCURSOR && LOWORD(lp) == HTCLIENT) {
            SetCursor(LoadCursorW(nullptr, IDC_ARROW));
            *result = 1;
            return true;
        }
        if (IsInputMessage(msg)) {
            *result = 0;
            return true;
        }
    }
    look::Message(window, msg, wp, lp);
    if (msg == WM_KEYDOWN && !(lp & (1LL << 30))) {
        if (wp == VK_F7) {
            const bool next = !free_camera::g_photo_cam.load(std::memory_order_relaxed);
            free_camera::g_photo_cam.store(next, std::memory_order_relaxed);
            *result = 0;
            return true;
        }
        if (wp == 'H' && free_camera::g_photo_cam.load(std::memory_order_relaxed) && !app::panel::IsOpen() &&
            !party_panel::Open()) {
            const bool next = !free_camera::g_hide_hud.load(std::memory_order_relaxed);
            free_camera::g_hide_hud.store(next, std::memory_order_relaxed);
            *result = 0;
            return true;
        }
    }
    if (full_screen::Asked(msg, wp, lp)) {
        full_screen::Toggle();
        *result = 0;
        return true;
    }
    if (full_screen::Echo(msg, wp)) return true;
    if (overlay::Message(msg, wp, lp) || launcher::comparison::Message(msg, wp, lp)) return true;
    const bool panel_open = app::panel::IsOpen();
    if (app::panel::Message(window, msg, wp, lp, result)) {
        if (panel_open != app::panel::IsOpen()) pointer::RefreshCursor(window);
        return true;
    }
    if (pointer::CursorMessage(window, msg, lp)) {
        *result = 1;
        return true;
    }
    if (!app::panel::IsOpen()) {
        typing::Message(msg, wp, lp);
        pointer::Message(window, msg, wp, lp);
    }
    return false;
}

void Init() {
    test_volume::Init();
    party_panel::Init();
    picture_hooks::Init();
    gpu::texturedumper::SetNames(pcsx2_names::Find);
    mods::Look();
    texture_packs::Look();
    mods::Apply();
    music_library::Look();
    stance::Load();
}

// The first reading of the settings asks the graphics card for Direct3D 12 and Vulkan, over 100 ms: done here, before
// the game starts, or opening the video settings would stall
void WindowUp(void* window) {
    app::panel::SettingsRows();
    look::Start(window);
}

}  // namespace

// what the runtime asks of the game; strings must be set, hooks may stay null
const app::GameInfo app::kGame = {
    .title = L"ReClub 3",         // window and splash
    .short_title = L"ReClub 3",   // message boxes
    .name = L"ReClub 3",          // window classes, crash dumps, handover event
    .log = "mc3",                 // log file prefix
    .settings = "settings.toml",  // settings file beside the exe
    .splash = L"splash",          // optional splash.png or splash.bmp beside the exe
    .missing = L"Put the game in the assets folder: its disc image (.iso), or default.xbe with its folders beside it.",
    .images = {{"default.xbe", "ReClub3"}},  // each recompiled xbe and its exe, for title launches
    .options = {{"console_frame_rate", &frame_rate::g_console, nullptr},
                {"ultrawide", &picture_shape::g_ultrawide, nullptr},
                {"fill_window", &picture_shape::g_fill, nullptr},
                {"notice_at_edge", &hud::g_notice_at_edge, nullptr},
                {"display_keep_shape", &hud::g_keep_shape, nullptr},
                {"display_kmh", &hud::g_kmh, nullptr},
                {"display_sharp", &hud::g_sharp, nullptr},
                {"display_gauges", &hud::g_gauges, nullptr},
                {"map_aligned", &hud::g_map_aligned, nullptr},
                {"display_race_info", &hud::g_race_info, nullptr},
                {"display_size", nullptr, &hud::g_size},
                {"display_margin", nullptr, &hud::g_margin},
                {"free_camera", &free_camera::g_enabled, nullptr},
                {"free_camera_mouse", &free_camera::g_mouse, nullptr},
                {"free_camera_invert", &free_camera::g_invert, nullptr},
                {"free_camera_speed", nullptr, &free_camera::g_speed},
                {"keyboard_typing", &typing::g_enabled, nullptr},
                {"effect_glow", &effects::g_glow, nullptr},
                {"effect_speed_blur", &effects::g_speed_blur, nullptr},
                {"effect_light_trails", &effects::g_light_trails, nullptr},
                {"effect_light_glows", &effects::g_light_glows, nullptr},
                {"effect_sun_glare", &effects::g_sun_glare, nullptr},
                {"effect_road_reflections", &effects::g_road_reflections, nullptr},
                {"effect_car_reflections", &effects::g_car_reflections, nullptr},
                {"effect_headlights", &effects::g_headlights, nullptr},
                {"effect_haze", &effects::g_haze, nullptr},
                {"effect_particles", &effects::g_particles, nullptr},
                {"effect_rain", &effects::g_rain, nullptr},
                {"effect_shadows", &effects::g_shadows, nullptr},
                {"effect_car_shadows", &effects::g_car_shadows, nullptr},
                {"effect_ambient_occlusion", &effects::g_ambient_occlusion, nullptr},
                {"effect_sharp_reflections", &effects::g_sharp_reflections, nullptr},
                {"effect_city_lights", &effects::g_city_lights, nullptr},
                {"effect_headlight_shadows", &effects::g_headlight_shadows, nullptr},
                {"effect_lamp_shadows", &effects::g_lamp_shadows, nullptr},
                {"effect_surface_relief", &effects::g_surface_relief, nullptr},
                {"effect_surface_grain", &effects::g_surface_grain, nullptr},
                {"effect_window_rooms", &effects::g_window_rooms, nullptr},
                {"effect_puddles", &effects::g_puddles, nullptr},
                {"effect_event_lights", &effects::g_event_lights, nullptr},
                {"effect_sun_moon", &effects::g_sun_moon, nullptr},
                {"effect_sky_light", &effects::g_sky_light, nullptr},
                {"effect_sky_beams", &effects::g_sky_beams, nullptr},
                {"effect_sun_rays", &effects::g_sun_rays, nullptr},
                {"effect_low_mist", &effects::g_low_mist, nullptr},
                {"effect_night_sky", &effects::g_night_sky, nullptr},
                {"effect_steam", &effects::g_steam, nullptr},
                {"effect_litter", &effects::g_litter, nullptr},
                {"people_falls", &effects::g_people_falls, nullptr},
                {"effect_grass", &effects::g_grass, nullptr},
                {"effect_foliage", &effects::g_foliage, nullptr},
                {"effect_trees", &effects::g_trees, nullptr},
                {"effect_clouds", &effects::g_clouds, nullptr},
                {"effect_lightning", &effects::g_lightning, nullptr},
                {"effect_car_paint", &effects::g_car_paint, nullptr},
                {"effect_car_shine", &effects::g_car_shine, nullptr},
                {"effect_car_damage", &effects::g_car_damage, nullptr},
                {"effect_broken_glass", &effects::g_broken_glass, nullptr},
                {"effect_distance_fog", &effects::g_distance_fog, nullptr},
                {"effect_light_beams", &effects::g_light_beams, nullptr},
                {"effect_real_smoke", &effects::g_real_smoke, nullptr},
                {"effect_rain_drops", &effects::g_rain_drops, nullptr},
                {"effect_rain_splashes", &effects::g_rain_splashes, nullptr},
                {"effect_wet_cars", &effects::g_wet_cars, nullptr},
                {"effect_beam_shadows", &effects::g_beam_shadows, nullptr},
                {"effect_motion_blur", &effects::g_motion_blur, nullptr},
                {"motion_blur_percent", nullptr, &effects::g_motion_blur_percent},
                {"effect_depth_blur", &effects::g_depth_blur, nullptr},
                {"effect_lens_drops", &effects::g_lens_drops, nullptr},
                {"effect_bounced_light", &effects::g_bounced_light, nullptr},
                {"bounced_light_percent", nullptr, &effects::g_bounced_light_percent},
                {"light_beams_percent", nullptr, &effects::g_light_beams_percent},
                {"effect_sharp_car_lamps", &effects::g_sharp_car_lamps, nullptr},
                {"effect_soft_car_reflections", &effects::g_soft_car_reflections, nullptr},
                {"ray_shadows", &ray_tracing::g_shadows, nullptr},
                {"ray_occlusion", &ray_tracing::g_occlusion, nullptr},
                {"ray_road_reflections", &ray_tracing::g_road_reflections, nullptr},
                {"ray_car_reflections", &ray_tracing::g_car_reflections, nullptr},
                {"ray_bounced_light", &ray_tracing::g_bounce, nullptr},
                {"hdr_lighting", &picture_look::g_hdr, nullptr},
                {"natural_glow", &picture_look::g_natural_glow, nullptr},
                {"natural_glow_percent", nullptr, &picture_look::g_glow},
                {"colour_style", nullptr, &picture_look::g_style},
                {"colour_style_percent", nullptr, &picture_look::g_strength},
                {"exposure", nullptr, &picture_look::g_exposure},
                {"draw_distance", nullptr, &draw_distance::g_percent},
                {"car_detail", nullptr, &draw_distance::g_car_percent},
                {"people_distance", nullptr, &draw_distance::g_people_percent},
                {"people_many", nullptr, &draw_distance::g_people_many},
                {"upscaling", nullptr, &upscaling::g_method},
                {"upscaling_quality", nullptr, &upscaling::g_quality},
                {"menu_mouse", &pointer::g_in_menus, nullptr},
                {"menu_quick", &quick_menus::g_enabled, nullptr},
                {"overlay", nullptr, &overlay::g_level},
                {"button_signs", nullptr, &pad_signs::g_setting},
                {"button_sharp", &pad_signs::g_sharp, nullptr},
                {"text_sharp", &fine_letters::g_on, nullptr},
                {"picture_sharp", &fine_pictures::g_on, nullptr},
                {"picture_photos", &fine_pictures::g_photos, nullptr},
                {"music_mixed", &music_library::g_mixed, nullptr},
                {"launcher", &launcher::g_show, nullptr},
                {"launcher_full_screen", &launcher::g_full_screen, nullptr},
                {"language", nullptr, &language::g_setting}},  // game settings kept in the settings file
    .load = LoadTables,                                        // reads more from the settings file's toml::table
    .save = SaveTables,                                        // writes more into it
    .init = Init,                                              // after the settings load, before the window and boot
    .start = launcher::Run,                                    // a window before the game; false leaves
    .loaded = nullptr,                                         // image in memory, before its entry point runs
    .window = WindowUp,                                        // the game window is up
    .message = Message,                                        // window messages first; true takes one
    .ui = DrawUi,                                              // ImGui drawing each frame
    .pad = PadHook,                                            // changes a polled pad
    .mapping = pad_mapping::For,                               // which button is which on a controller
    .rumble = nullptr,                                         // changes a rumble before it is set
    .frame_aspect = picture_shape::Shown,                      // how wide the picture is shown
    .language = language::Console,                             // what the console says its language is
};
