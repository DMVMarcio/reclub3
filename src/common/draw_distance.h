#pragma once
#include <algorithm>
#include <cstdint>

// How far away the city's objects (street lamps, trees, signs) and the traffic show, and the cars of a race keep their
// finer models (src/game/draw_distance.cpp).
namespace draw_distance {

inline constexpr uint32_t kChoices[] = {100, 150, 200, 300, 400};  // percent of the console's distances

inline uint32_t g_percent = 200;      // the settings
inline uint32_t g_car_percent = 300;  // of the race's cars

inline float Times() { return std::clamp(g_percent, 100u, 400u) / 100.0f; }
inline float CarTimes() { return std::clamp(g_car_percent, 100u, 400u) / 100.0f; }

}  // namespace draw_distance
