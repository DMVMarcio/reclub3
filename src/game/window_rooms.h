#pragma once
// Rooms behind the glass of the city's windows, in place of a flat picture on it.
#include <cstdint>
#include <string>

#include "gpu/state.h"

namespace window_rooms {

constexpr uint32_t kVariant = 2;  // of the shaders of a wall with windows

// on the game's thread, around each of the game's draws
void BeforeDraw(gpu::State& state);
void AfterDraw(gpu::State& state);

// on the render thread
uint32_t Variant(const gpu::State& state);  // 0 for the console's shaders
std::string Vertex(std::string hlsl);
std::string Pixel(std::string hlsl);

}  // namespace window_rooms
