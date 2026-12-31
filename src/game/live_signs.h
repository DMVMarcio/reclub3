#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "game/light_sources.h"
#include "gpu/state.h"
#include "gpu/vertex.h"

// The signs of shops: neon and light boxes shine, light the street before them, and a few of them blink or fail.
namespace live_signs {

constexpr uint32_t kVariant = 4;  // of the shaders of a sign

// game thread
void BeforeDraw(gpu::State& state);  // around each of the game's draws
void AfterDraw(gpu::State& state);
void Add(const scene::Camera& camera, std::vector<light_sources::Light>& out);  // the light of those near

// render thread
void Draw(const gpu::State& state, const gpu::Assembled& geometry);  // before each draw
void Constants(float (*registers)[4]);
uint32_t Variant(const gpu::State& state);  // 0 for the console's shaders
std::string Vertex(std::string hlsl);
std::string Pixel(std::string hlsl);

}  // namespace live_signs
