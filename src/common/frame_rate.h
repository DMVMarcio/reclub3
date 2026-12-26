#pragma once

// The game's frame rate (src/game/frame_rate.cpp). It follows the fps_cap setting unless console_frame_rate is on.
namespace frame_rate {

inline bool g_console = false;  // the console's own: 30 fps, and menus at half their speed

float ConsoleFrames();  // how much of a frame of the console's 30 fps this one is: 0.5 at 60

}  // namespace frame_rate
