#pragma once
#include <cstdint>

// Light and colour of the city's finished picture (src/game/picture_look.cpp). Each off or at its first value leaves
// the console's.
namespace picture_look {

inline bool g_hdr = true;           // light adds up past white, and a curve brings it back to the screen
inline bool g_natural_glow = true;  // the glow of everything bright, instead of the console's

enum Style : uint32_t { kOriginal, kNatural, kVivid, kCinema, kNeon, kStyles };
inline constexpr const char* kStyleNames[kStyles] = {"ORIGINAL", "NATURAL", "VIVID", "CINEMA", "NEON"};
inline uint32_t g_style = kNatural;

inline constexpr uint32_t kStrengths[] = {25, 50, 75, 100, 125, 150};
inline uint32_t g_strength = 100;  // percent, of the style
inline constexpr uint32_t kGlows[] = {25, 50, 75, 100, 150, 200};
inline uint32_t g_glow = 100;  // percent, of the natural glow
inline constexpr uint32_t kExposures[] = {70, 80, 90, 100, 110, 120, 130, 150};
inline uint32_t g_exposure = 100;  // percent

}  // namespace picture_look
