#pragma once
#include <cstdint>
#include <string>

#include "gpu/state.h"

// Joints, cracks, tiles and windows of the city's walls and grounds with a depth of their own: what stands out hides what
// lies behind it, and throws a shadow into it.
namespace real_depth {

constexpr uint32_t kVariant = 1 << 24;  // of the shaders of such a surface, added to that of a wall with windows

// on the game's thread, around each of the game's draws, once window_rooms.cpp and worn_road.cpp had theirs
void BeforeDraw(gpu::State& state);
void AfterDraw(gpu::State& state);
float Strength();  // how deep things are to be, 1 as they would be and 0 for flat

// on the render thread
uint32_t Variant(const gpu::State& state);  // 0 for a flat one
std::string Vertex(std::string hlsl);
std::string Pixel(std::string hlsl);

}  // namespace real_depth
