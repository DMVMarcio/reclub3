#pragma once
#include <cstdint>

#include "game/scene.h"
#include "gpu/render_hooks.h"

// What stands along the road, its signs, lights and cars, in the wet road.
namespace wet_road {

bool Wanted();
void SendRoad(const scene::Camera& camera);  // the road is drawn, and nothing over it
void SendScene();                            // all it reflects is

// on the render thread
void Mark(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
void Draw(gpu::RenderContext& context, const gpu::State& state);
// tells it where the sea and canals are, once the road is marked: metres ahead in the last number, 0 elsewhere. False
// when this view has no reflections
bool AddWater(gpu::RenderContext& context, gpu::Picture& water);
gpu::Picture* Road();  // how wet each pixel is and metres ahead, from the first to the second; null at other times
// once a view: how many metres from each pixel of the road what it reflects is, and how bright that is; null for none
gpu::Picture* Mirrored();
// the colour of the sky over the roofs. The game's haze has it, and the darker the hour the more of it is the city's light
void ReadSky(const gpu::State& state, float sky[3]);
void Reset();  // the renderer dropped its pictures

}  // namespace wet_road
