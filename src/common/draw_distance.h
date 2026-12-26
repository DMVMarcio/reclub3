#pragma once
#include <algorithm>
#include <cstdint>

// How far away the city's objects (street lamps, trees, signs), the traffic and the people show, and the cars of a race
// keep their finer models (src/game/draw_distance.cpp).
namespace draw_distance {

inline constexpr uint32_t kChoices[] = {100, 150, 200, 300, 400};  // percent of the console's distances
inline constexpr uint32_t kManyChoices[] = {100, 150, 200};        // and of its people

inline uint32_t g_percent = 200;         // the settings
inline uint32_t g_car_percent = 300;     // of the race's cars
inline uint32_t g_people_percent = 300;  // of the people on the pavements
inline uint32_t g_people_many = 200;     // and how many of them walk about (src/game/people.cpp)

inline float Times() { return std::clamp(g_percent, 100u, 400u) / 100.0f; }
inline float CarTimes() { return std::clamp(g_car_percent, 100u, 400u) / 100.0f; }
inline float PeopleTimes() { return std::clamp(g_people_percent, 100u, 400u) / 100.0f; }

}  // namespace draw_distance
