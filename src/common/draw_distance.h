#pragma once
#include <algorithm>
#include <cstdint>

// How far away the city's objects (street lamps, trees, signs) and the traffic show (src/game/draw_distance.cpp).
namespace draw_distance {

inline constexpr uint32_t kChoices[] = {100, 150, 200, 300, 400};  // percent of the console's distances

inline uint32_t g_percent = 200;  // the setting

inline float Times() { return std::clamp(g_percent, 100u, 400u) / 100.0f; }

}  // namespace draw_distance
