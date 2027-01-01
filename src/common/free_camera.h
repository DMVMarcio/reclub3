#pragma once
#include <atomic>
#include <cstdint>

// The settings of the camera turned around the car by the player (src/game/free_camera.cpp, src/input/look.cpp).
namespace free_camera {

inline bool g_enabled = true;
inline bool g_mouse = true;     // the mouse turns it too, and its pointer is held and hidden while driving
inline bool g_invert = false;   // up and down
inline bool g_stunts = false;   // jumps, two wheels and the like still go to the game's own cameras
inline uint32_t g_speed = 100;  // percent
constexpr uint32_t kSpeeds[] = {25, 50, 75, 100, 125, 150, 175, 200, 250, 300};

// Detached photo/fly free cam (F7) and full in-game HUD toggle (H) for clean screenshots.
inline std::atomic<bool> g_photo_cam{false};
inline std::atomic<bool> g_hide_hud{false};
inline std::atomic<float> g_photo_speed{12.0f};  // metres per second

}  // namespace free_camera
