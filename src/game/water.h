#pragma once
#include <cstdint>
#include <string>

#include "game/scene.h"
#include "gpu/render_hooks.h"

// Our own water for the sea, rivers and canals of the cities: waves, a colour that deepens looking down, foam by the
// shore, and with wet_road.cpp the city in it.
namespace water {

constexpr uint32_t kVariant = 1 << 25;  // of the pixel shader of the game's water

// on the game's thread, around each of the game's draws
void BeforeDraw(gpu::State& state);
void AfterDraw(gpu::State& state);
bool Wanted();
bool Any();                              // some was drawn since the last Send
float Seconds();                         // of its waves, 0 without them
float Sea();                             // how open the city's water is: 1 for the sea, 0 for canals
void Send(const scene::Camera& camera);  // paints what was drawn since the last time

// on the render thread
uint32_t Variant(const gpu::State& state);
std::string Pixel(std::string hlsl);
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
void Reset();

}  // namespace water
