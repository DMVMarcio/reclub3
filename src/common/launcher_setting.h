#pragma once

namespace launcher {

// the settings: a window before the game to set it up (src/launcher/launcher.cpp). Off, Shift held at the start shows it
inline bool g_show = true;
inline bool g_full_screen = false;  // that window fills the screen
inline bool g_dlss_told = false;    // it has told once that the graphics card runs DLSS

}  // namespace launcher
