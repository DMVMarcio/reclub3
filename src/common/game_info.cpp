#include "app/app.h"
#include "app/panel.h"
#include "common/frame_rate.h"
#include "common/keyboard.h"
#include "common/language.h"
#include "common/test_volume.h"
#include "core/input.h"

namespace {

// the keyboard joins the first controller; the open settings panel then takes both
void PadHook(int port, input::Pad& pad) {
    keyboard::Apply(port, pad);
    app::panel::Pad(port, pad);
}

// The first reading of the settings asks the graphics card for Direct3D 12 and Vulkan, over 100 ms: done here, before
// the game starts, or opening its Video Options would stall
void WarmSettings(void*) { app::panel::SettingsRows(); }

}  // namespace

// what the runtime asks of the game; strings must be set, hooks may stay null
const app::GameInfo app::kGame = {
    .title = L"Midnight Club 3: DUB Edition Remix",  // window and splash
    .short_title = L"Midnight Club 3",               // message boxes
    .name = L"Midnight Club 3",                      // window classes, crash dumps, handover event
    .log = "mc3",                                    // log file prefix
    .settings = "settings.toml",                     // settings file beside the exe
    .splash = L"splash",                             // optional splash.png or splash.bmp beside the exe
    .missing = L"Put the game in the assets folder: its disc image (.iso), or default.xbe with its folders beside it.",
    .images = {{"default.xbe", "MC3"}},  // each recompiled xbe and its exe, for title launches
    .options = {{"console_frame_rate", &frame_rate::g_console, nullptr},
                {"language", nullptr, &language::g_console}},  // game settings kept in the settings file
    .load = keyboard::Load,                                    // reads more from the settings file's toml::table
    .save = keyboard::Save,                                    // writes more into it
    .init = test_volume::Init,                                 // after the settings load, before the window and boot
    .loaded = nullptr,                                         // image in memory, before its entry point runs
    .window = WarmSettings,                                    // the game window is up
    .message = app::panel::Message,                            // window messages first; true takes one
    .ui = app::panel::Draw,                                    // ImGui drawing each frame, the settings panel on F10
    .pad = PadHook,                                            // changes a polled pad
    .rumble = nullptr,                                         // changes a rumble before it is set
    .language = language::Get,                                 // what the console says its language is
};
