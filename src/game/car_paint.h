#pragma once
#include <cstdint>
#include <string>

#include "game/light_sources.h"
#include "game/scene.h"
#include "gpu/render_hooks.h"

// Paint under a clear coat, chrome, glass and rubber told apart, and the lamps of the city on the bodies of cars.
namespace car_paint {

bool Wanted();
void SendBegin(const scene::Camera& camera);  // a view of the race begins
void SendEnd();
void Keep(std::vector<light_sources::Light> lights);  // of the view drawn, for the next one

// on the game's thread, around each draw
void BeforeDraw(gpu::State& state);
void AfterDraw(gpu::State& state);

// on the render thread
void Begin(const float* values, uint32_t count);
scene::Vec3 Eye();                          // where the view is seen from
uint32_t Variant(const gpu::State& state);  // of a draw's shaders, 0 for those that stay the console's
std::string Vertex(std::string hlsl);
std::string Pixel(std::string hlsl, uint32_t variant);
void Constants(float (*registers)[4]);

}  // namespace car_paint
