#pragma once

// The game's frame rate (src/game/frame_rate.cpp). It follows the fps_cap setting unless console_timing is on.
namespace frame_rate {

inline bool g_console = false;  // the console's own: 30 fps, and menus at half their speed

inline float g_pace = 1;  // of the play against the clock, for the slow motion of mods

float ConsoleFrames();  // how much of a frame of the console's 30 fps this one is: 0.5 at 60
// what a Flash movie that starts is ahead, in seconds, so that its first frame runs when the console ran it
float MovieLead();

}  // namespace frame_rate
