#pragma once
#include <memory>

#include "gpu/render_hooks.h"
#include "gpu/texture.h"

// Where grass grows. The game has it only in the pictures of its ground, some of which are half lawn and half pavement:
// what is green in them tells it. city_shape.cpp hands over the ground as it goes over the city.
namespace grass_land {

struct Mask;
struct Corner {
    float place[3], uv[2];
};

// of the render thread
void Begin();                                             // another city
std::shared_ptr<const Mask> Of(const gpu::State& state);  // of the picture bound to the first stage; null without grass
void Add(const std::shared_ptr<const Mask>& mask, const Corner (&corners)[3]);
void End();  // all of the city was handed over

constexpr int kSide = 512;      // places across a map
constexpr float kPlace = 0.2f;  // metres
constexpr float kNone = -500;   // of a place without grass
struct Area {
    float corner[2];  // x and z of its first place
};
// the height of the grass around a place, one float for each of its places; null when there is none, or not yet
gpu::Picture* Map(gpu::RenderContext& context, const float at[2], Area& area);
void Reset();

}  // namespace grass_land
