#pragma once
#include "gpu/render_hooks.h"
#include "gpu/state.h"

// Reflections of all that stands around, also of what the picture does not show, in the wet road and in cars.
namespace ray_reflections {

// what each wet pixel of the road reflects, as wet_road finds it over the picture: colour times how much of it there is,
// which is in alpha. `road` is wet_road's. Null when it could not
gpu::Picture* FindRoad(gpu::RenderContext& context, const gpu::TargetBase& target, gpu::Picture* depth,
                       gpu::Picture* scene, gpu::Picture* road, gpu::Picture* faces, const float sky[3]);
void DrawCars(gpu::RenderContext& context, const gpu::State& state);  // the paint and windows of cars, into the picture
void Reset();                                                         // the renderer dropped its pictures

}  // namespace ray_reflections
