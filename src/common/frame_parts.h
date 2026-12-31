#pragma once
#include <atomic>
#include <cstdint>

#include "core/cost.h"

// What the profiler tells apart in a frame: the parts its time is counted by (core/cost.h), and what there is a number of
namespace frame_parts {

enum Part : uint8_t {
    kRest = cost::kRest,
    kWaits = cost::kWaits,
    kShown = cost::kShown,
    // of the game
    kSimulation = cost::kFirstFree,
    kTraffic,
    kPeople,
    kNetwork,
    kCity,
    kSky,
    kCars,
    kRoadPicture,  // the two pictures that the road and the cars reflect
    kCarPicture,
    kEffects,
    kParticles,
    kDisplay,
    // ours, by the names of their options
    kAmbientOcclusion,
    kSurfaces,
    kCarShadows,
    kWetRoad,
    kLights,
    kFog,
    kBouncedLight,
    kLightBeams,
    kSmoke,
    kRain,
    kClouds,
    kSkyLight,
    kSunRays,
    kLowMist,
    kNightSky,
    kSunMoon,
    kLightning,
    kGrass,
    kTrees,
    kLitter,
    kRayScene,
    kRayCars,
    kLook,
    kReplayFocus,
    kMotionBlur,
    kLensDrops,
    kUpscaling,
    kFrameGeneration,
    kPartCount
};
static_assert(kPartCount <= cost::kParts);

// texts of src/menu/menu_text.cpp
constexpr const char* kNames[kPartCount] = {"PART REST",          "PART WAITS",       "PART SHOWN",
                                            "PART SIMULATION",    "PART TRAFFIC",     "PART PEOPLE",
                                            "PART NETWORK",       "PART CITY",        "PART SKY",
                                            "PART CARS",          "ROAD REFLECTIONS", "CAR REFLECTIONS",
                                            "PART EFFECTS",       "SMOKE AND SPARKS", "PART DISPLAY",
                                            "AMBIENT OCCLUSION",  "SURFACE DETAIL",   "SOFT CAR SHADOW",
                                            "SHARP REFLECTIONS",  "DYNAMIC LIGHTS",   "DISTANCE FOG",
                                            "BOUNCED LIGHT",      "LIGHT BEAMS",      "REALISTIC SMOKE",
                                            "LIT RAIN",           "CLOUDS",           "SKY LIGHT",
                                            "SUN RAYS",           "LOW MIST",         "NIGHT SKY",
                                            "SUN AND MOON",       "LIGHTNING",        "GRASS",
                                            "VOLUMETRIC FOLIAGE", "STREET LITTER",    "PART RAY SCENE",
                                            "RAY TRACED CARS",    "HDR LIGHTING",     "REPLAY FOCUS",
                                            "MOTION BLUR",        "LENS DROPS",       "UPSCALING",
                                            "FRAME GENERATION"};

// What may pile up. Written where each is made, read by the profiler
enum Count : uint8_t { kDraws, kPuffs, kGameParticles, kLamps, kTrafficCars, kRayThings, kGameMemory, kCountCount };
constexpr const char* kCountNames[kCountCount] = {"COUNT DRAWS",      "COUNT PUFFS",   "COUNT PARTICLES",
                                                  "COUNT LAMPS",      "COUNT TRAFFIC", "COUNT RAY THINGS",
                                                  "COUNT GAME MEMORY"};
inline std::atomic<uint32_t> g_counts[kCountCount]{};

}  // namespace frame_parts
