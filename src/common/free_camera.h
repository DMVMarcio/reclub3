#pragma once
#include <cstdint>

// The settings of the camera turned around the car by the player (src/game/free_camera.cpp, src/input/look.cpp).
namespace free_camera {

inline bool g_enabled = true;
inline bool g_mouse = true;     // the mouse turns it too, and its pointer is held and hidden while driving
inline bool g_invert = false;   // up and down
inline uint32_t g_speed = 100;  // percent
constexpr uint32_t kSpeeds[] = {25, 50, 75, 100, 125, 150, 175, 200, 250, 300};

}  // namespace free_camera
