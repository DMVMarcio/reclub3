#pragma once
#include "gpu/render_hooks.h"
#include "gpu/vertex.h"
#include "kernel/kernel.h"

// How high the city stands at each place, all of it and not only what is in sight, for the shadows of its buildings.
namespace city_shape {

// a square of the land, in metres
struct Land {
    float middle[2];  // x and z
    float size;
};

// game thread, while the city is drawn: takes some of its blocks a frame until it has them all
void Gather(X86Context& ctx);

void BeforeDraw();  // of each draw

// render thread
void Command(const float* values, uint32_t count);                   // of scene::kCityShape
bool Take(const gpu::State& state, const gpu::Assembled& geometry);  // true for a draw that is only to be taken
// metres in R16_FLOAT, kNowhere where the city has nothing; null until all of a city is known. `land` is changed with it,
// and `city` is another number for each
gpu::Picture* Heights(gpu::RenderContext& context, Land& land, uint32_t& city);
void Reset();

constexpr float kNowhere = -500;

}  // namespace city_shape
