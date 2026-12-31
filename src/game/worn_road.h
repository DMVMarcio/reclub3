#pragma once
#include <cstdint>
#include <string>

#include "gpu/state.h"

// What years of traffic leave on the streets: patches, cracks, oil, tyre marks and markings that wear off.
namespace worn_road {

constexpr uint32_t kVariant = 3;  // of the shaders of a street

// on the game's thread, around each of the game's draws
void BeforeDraw(gpu::State& state);
void AfterDraw(gpu::State& state);

// on the render thread
uint32_t Variant(const gpu::State& state);  // 0 for the console's shaders
std::string Vertex(std::string hlsl);
std::string Pixel(std::string hlsl);

}  // namespace worn_road
