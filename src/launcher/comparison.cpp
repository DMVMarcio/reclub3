#include "launcher/comparison.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>

#include "app/app.h"
#include "launcher/profiles.h"
#include "menu/overlay.h"

namespace launcher::comparison {

namespace {

constexpr uint32_t kLines = 480;  // of the console's picture

std::atomic<bool> g_asked = false;
bool g_on = false;
own_profiles::Values g_players, g_consoles;  // as they were when the comparison began

void Begin() {
    g_players = own_profiles::Current();
    profiles::ShowOriginal();
    app::Settings& s = app::Get();
    s.custom_textures = false;
    const uint32_t high = std::max(app::CachedOutput().height, kLines);
    s.render_percent = (kLines * 100 + high - 1) / high;
    g_consoles = own_profiles::Current();
    g_on = true;
}

void End() {
    const own_profiles::Values players = Players();
    g_on = false;
    own_profiles::Apply(players);
}

}  // namespace

bool On() { return g_on; }

own_profiles::Values Players() {
    own_profiles::Values out = g_players;
    for (const auto& [key, value] : own_profiles::Shown())
        if (auto was = g_consoles.find(key); was != g_consoles.end() && was->second != value) out[key] = value;
    return out;
}

bool Message(uint32_t msg, uintptr_t wp, intptr_t lp) {
    constexpr intptr_t kHeld = 1 << 30;  // the key was down already
    if (msg != WM_KEYDOWN || wp != VK_F8) return false;
    if (!(lp & kHeld)) g_asked = true;
    return true;
}

void Step() {
    if (!g_asked.exchange(false)) return;
    g_on ? End() : Begin();
    overlay::Tell(g_on ? "ORIGINAL GRAPHICS" : "YOUR GRAPHICS");
}

}  // namespace launcher::comparison
