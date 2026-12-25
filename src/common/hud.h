#pragma once
#include <cstdint>

// The race's display (src/game/race_display.cpp, gauges.cpp, hud_notice.cpp).
namespace hud {

// the settings
inline bool g_keep_shape = true;  // never stretched with the picture, each part held at its own side
inline bool g_kmh = false;        // speed in kilometres per hour, not miles
inline bool g_sharp = true;       // finer gauges, signs and letters
// the blue notice at the picture's edge, not a television's border in
inline bool g_notice_at_edge = true;

inline bool g_map_aligned = true;                 // the map's picture moved to where the city's streets are
inline bool g_gauges = true, g_race_info = true;  // which parts are shown; the game asks for the others itself

inline uint32_t g_size = 100;  // percent of the console's
constexpr uint32_t kSizes[] = {60, 70, 80, 90, 100, 110, 120, 130, 140, 150};
// the space at the picture's sides, percent of the console's, made for televisions that cut them
inline uint32_t g_margin = 100;
constexpr uint32_t kMargins[] = {10, 25, 50, 75, 100, 125, 150};

}  // namespace hud
