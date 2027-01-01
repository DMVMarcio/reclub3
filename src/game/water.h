#pragma once
#include <cstdint>
#include <string>

#include "game/scene.h"
#include "gpu/render_hooks.h"

// Our own water for the sea, rivers and canals of the cities: waves, a colour that deepens looking down, foam by the
// shore, and with wet_road.cpp the city in it.
namespace water {

constexpr uint32_t kVariant = 1 << 25, kFoamVariant = 1 << 26;  // of the shaders of the game's water, and a beach's

// on the game's thread, around each of the game's draws
void BeforeDraw(gpu::State& state);
void AfterDraw(gpu::State& state);
bool Wanted();
bool Any();                               // some was drawn since the last Send
float Seconds();                          // of its waves, 0 without them
float Sea();                              // how open the city's water is: 1 for the sea, 0 for canals
void Begin(const scene::Camera& camera);  // keeps what is under it, before the first that is drawn
void Send(const scene::Camera& camera);   // paints what was drawn since the last time
bool Hazy();                              // the open sea was painted, and lacks the air over it
void SendHaze();                          // after any mist and fog, which the sky behind it does not get

// on the render thread
uint32_t Variant(const gpu::State& state);
bool IsSurf(const gpu::State& state);  // the strip a beach's waves come on, as the game or we draw it
std::string Vertex(std::string hlsl);
std::string Pixel(std::string hlsl, uint32_t variant);
void DrawUnder(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
void DrawHaze(gpu::RenderContext& context, const gpu::State& state);
void Reset();

}  // namespace water
