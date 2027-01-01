#pragma once
#include <array>
#include <cstdint>

// The race's picture at the points where passes of our own go into it: over the city, before any car, headlight or
// glow, and at the end, before smoke and rain.
namespace scene {

// of the render hooks: what each pass is sent with (d3d::Post)
enum Command : uint32_t {
    kAmbientOcclusion = 1,
    kCarShadows,
    kWetRoad,
    kReflections,
    kCityDrawn,
    kLights,
    kFog,
    kPaintMap,
    kShape,
    kSceneBegin,
    kSceneEnd,
    kRaysBegin,
    kRaysEnd,
    kMaterials,
    kDisplayPart,
    kCarPaint,
    kLightBeams,
    kBouncedLight,
    kPuffs,
    kRain,
    kClouds,
    kCityShape,
    kSunMoon,
    kSkyLight,
    kSunRays,
    kLitter,
    kFlash,
    kRayBlock,
    kLowMist,
    kNightSky,
    kGrass,
    kFoliageBegin,
    kCarWear,
    kTyreMarks,
    kHotAir,
    kSunCasters,
    kCityMirror,
    kSmokeShade,
    kSolid,
    kGlowPictures,
    kGlowBlur,
    kFrameNumber,
    kWater,
    kUnderWater,
    kSeaHaze,
    kModPiece,
    kPart
};

using Vec3 = std::array<float, 3>;

inline Vec3 operator+(const Vec3& a, const Vec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
inline Vec3 operator-(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline Vec3 operator*(const Vec3& a, float f) { return {a[0] * f, a[1] * f, a[2] * f}; }
inline float Dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

struct Camera {
    Vec3 right, up, back, place;
    float wide, high;           // the slopes of the view's edges
    float middle[2], scale[2];  // of the picture, in the console's pixels
    // metres ahead of the camera: depth_offset / (depth_scale - 1 + r), r the renderer's depth, which is reversed
    float depth_scale, depth_offset;
};

// on the game's thread, before the first water of a view is drawn
void BeforeWater();

}  // namespace scene
