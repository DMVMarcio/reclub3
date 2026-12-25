#pragma once
#include <cstdint>

namespace launcher {

// the setting: a window before the game to set it up (src/launcher/launcher.cpp). Off, Shift held at the start shows it
inline bool g_show = true;

// what the player had set by hand before taking one of the ready profiles, packed by src/launcher/profiles.cpp. The
// first is 0 while there is none
inline uint32_t g_custom_flags = 0, g_custom_picture = 0, g_custom_rest = 0;

}  // namespace launcher
