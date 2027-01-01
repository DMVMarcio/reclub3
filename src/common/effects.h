#pragma once
#include <cstdint>

// The game's own effects, each with a setting: on, the picture is the console's (src/game/effects.cpp).
namespace effects {

inline bool g_glow = true;               // the soft halo around bright parts of the picture
inline bool g_speed_blur = true;         // the edges of the picture blur as the car speeds up
inline bool g_light_trails = false;      // lamps and signs leave streaks at speed (on by default only in Original)
inline bool g_light_glows = true;        // stars and cones of street lamps and car lights
inline bool g_sun_glare = true;          // the glare around the sun or the moon
inline bool g_road_reflections = true;   // the city in the wet road
inline bool g_car_reflections = true;    // the city in the paint and windows of cars
inline bool g_headlights = true;         // the light of the player's headlights on the road
inline bool g_haze = true;               // the drifting haze between the buildings
inline bool g_particles = true;          // smoke, spray and sparks
inline bool g_rain = true;               // falling rain and its drops; the road stays wet
inline bool g_shadows = true;            // under the cars of the traffic
inline bool g_car_shadows = true;        // a soft one under the race's cars (src/game/car_shadow.cpp), or the console's
inline bool g_ambient_occlusion = true;  // corners and the foot of walls darker (src/game/ambient_occlusion.cpp)
inline bool g_sharp_reflections = true;  // buildings, signs and cars in the wet road (src/game/wet_road.cpp)
inline bool g_city_lights = true;        // lamps and headlights light walls and cars (src/game/city_lights.cpp)
inline bool g_headlight_shadows = true;  // and what stands in the way of headlights casts a shadow
inline bool g_lamp_shadows = true;       // the same for the nearest street lamps
inline bool g_distance_fog = true;       // the city fades with the distance (src/game/distance_fog.cpp)
inline bool g_surface_relief = true;     // joints and cracks of walls and streets stand out (src/game/materials.cpp)
inline bool g_real_depth = true;         // and have a depth of their own (src/game/real_depth.cpp)
inline constexpr uint32_t kDepthStrengths[] = {50, 75, 100, 150, 200};
inline uint32_t g_real_depth_percent = 100;
inline bool g_surface_grain = true;  // stones and stains finer than the city's textures
inline bool g_light_beams = true;    // of lamps and headlights, in the air
inline constexpr uint32_t kBeamStrengths[] = {25, 50, 75, 100, 150, 200};
inline uint32_t g_light_beams_percent = 100;
inline bool g_bounced_light = true;  // of signs and lit surfaces, on what is around them
inline constexpr uint32_t kBounceStrengths[] = {25, 50, 75, 100, 150, 200};
inline uint32_t g_bounced_light_percent = 100;
inline bool g_real_smoke = true;     // smoke and spray with a shape, lit by lamps (src/game/puffs.cpp)
inline bool g_smoke_shadows = true;  // smoke in the way of lights (src/game/smoke_shade.cpp)
inline bool g_changing_rain = true;  // rain that comes and goes, with drops of ours (src/game/weather.cpp)
inline bool g_rain_drops = true;     // drops one by one, lit by lamps (src/game/rain.cpp)
inline bool g_rain_splashes = true;  // where they land, and rings in puddles
inline bool g_wet_cars = true;       // drops and running water on cars (src/game/car_paint.cpp)
inline bool g_beam_shadows = true;   // what stands in the way of a beam cuts it (src/game/light_beams.cpp)
inline bool g_motion_blur = true;    // what moves blurs along its way (src/game/motion_blur.cpp), in place of the edges
inline constexpr uint32_t kMotionBlurStrengths[] = {25, 50, 75, 100, 150, 200};
inline uint32_t g_motion_blur_percent = 100;
inline bool g_depth_blur = false;   // in replays, what is far from the car is out of focus (src/game/depth_blur.cpp)
inline bool g_lens_drops = true;    // rain on the lens (src/game/lens_drops.cpp)
inline bool g_window_rooms = true;  // rooms stand back from the glass of the city's windows, which reflects the street
inline bool g_sun_moon = true;      // a disc for the sun and the moon (src/game/sun_moon.cpp)
inline bool g_sky_light = true;     // their light on the city, and the shadows of buildings (src/game/sky_light.cpp)
inline bool g_sun_shadows = true;   // and of cars, trees and lamp posts (src/game/sun_casters.cpp)
inline bool g_sky_beams = true;     // and in the air (src/game/sky_light.cpp)
inline bool g_low_mist = true;      // banks of it by the water and in low streets (src/game/low_mist.cpp)
inline bool g_night_sky = true;     // stars, and lights in the distance (src/game/night_sky.cpp)
inline bool g_steam = true;         // rising from the ground in the streets (src/game/steam.cpp)
inline bool g_litter = true;        // leaves and paper there, which cars raise (src/game/litter.cpp)
inline bool g_people_falls = true;  // people whom a car touches fall, and get up (src/game/people_falls.cpp)
inline bool g_grass = true;         // tufts of it near the camera (src/game/grass.cpp)
inline bool g_foliage = false;      // trees with crowns of leaves (src/game/foliage.cpp)
inline bool g_trees = true;         // they sway in the wind (src/game/trees.cpp)
inline bool g_sun_rays = true;      // sun and moon through gaps in the clouds (src/game/sun_rays.cpp)
inline bool g_clouds = true;        // clouds with volume over the city (src/game/clouds.cpp)
inline bool g_lightning = true;     // lightning in rain, which lights the street (src/game/lightning.cpp)
inline bool g_event_lights = true;  // light of nitro, sparks, neon and the police (src/game/event_lights.cpp)
inline bool g_water = true;         // waves and the city in the sea and canals (src/game/water.cpp)
inline bool g_puddles = true;       // water stands on the wet road
inline bool g_live_signs = true;    // neon that shines, blinks and fails (src/game/live_signs.cpp)
inline bool g_worn_road = true;     // patches, cracks, stains and worn markings (src/game/worn_road.cpp)
inline bool g_car_paint = true;     // paint, chrome, glass and rubber each reflect their way (src/game/car_paint.cpp)
inline bool g_car_shine = true;     // and lamps shine on them
inline bool g_car_damage = true;    // fine scratches, and dents that the light follows (src/game/car_damage_hlsl.h)
inline bool g_broken_glass = true;  // sharp cracks and shards in their windows (src/game/glass_damage_hlsl.h)
inline bool g_brake_glow = true;    // discs get hot where a car brakes hard (src/game/car_wear.cpp)
inline bool g_car_dirt = true;      // cars gather dirt, which rain washes off
inline bool g_exhaust_heat = true;  // the air behind exhausts shakes (src/game/hot_air.cpp)
inline bool g_tyre_marks = true;    // rubber stays where tyres slide (src/game/tyre_marks.cpp)
inline bool g_soft_car_reflections = true;  // no hard stripes in the paint of cars (src/game/paint_map.cpp)
inline bool g_city_mirror = true;           // and the street they stand in shows in it (src/game/city_mirror.cpp)
inline bool g_sharp_car_lamps = true;       // the glow of cars' lamps stays on them far away (src/game/car_lamps.cpp)

}  // namespace effects
