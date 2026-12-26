#pragma once
#include <atomic>

// Light followed ray by ray through the city, on graphics cards made for it. Each use has a setting, and without it the
// effect of the same name that every card can draw stays (src/common/effects.h).
namespace ray_tracing {

// whether the renderer and the graphics card in use can, found out as the renderer starts
inline std::atomic<bool> g_available = false;

inline bool g_shadows = false;           // of headlights and lamps (src/game/ray_shadows.cpp)
inline bool g_occlusion = false;         // corners and the foot of walls (src/game/ray_occlusion.cpp)
inline bool g_road_reflections = false;  // in the wet road (src/game/ray_reflections.cpp)
inline bool g_car_reflections = false;   // in the paint and windows of cars
inline bool g_bounce = false;            // light from signs and lit surfaces (src/game/ray_bounce.cpp)

inline bool Shadows() { return g_shadows && g_available; }
inline bool Occlusion() { return g_occlusion && g_available; }
inline bool RoadReflections() { return g_road_reflections && g_available; }
inline bool CarReflections() { return g_car_reflections && g_available; }
inline bool Bounce() { return g_bounce && g_available; }
inline bool Any() { return Shadows() || Occlusion() || RoadReflections() || CarReflections() || Bounce(); }

}  // namespace ray_tracing
