#pragma once
#include "game/scene.h"
#include "gpu/render_hooks.h"
#include "gpu/vertex.h"
#include "kernel/kernel.h"

// How high the city stands at each place, all of it and not only what is in sight, for the shadows of its buildings and
// for what they keep dry.
namespace city_shape {

// a square of the land, in metres
struct Land {
    float middle[2];  // x and z
    float size;
};

// game thread, while the city is drawn: takes some of its blocks a frame until it has them all
void Gather(X86Context& ctx);

// something of the city hangs or stands over the place; false until all of the city is known
bool Covered(const scene::Vec3& at);

void BeforeDraw();  // of each draw

// render thread
void Command(const float* values, uint32_t count);                   // of scene::kCityShape
bool Take(const gpu::State& state, const gpu::Assembled& geometry);  // true for a draw that is only to be taken
// metres in R16_FLOAT, kNowhere where the city has nothing; null until all of a city is known. `land` is changed with it,
// and `city` is another number for each
gpu::Picture* Heights(gpu::RenderContext& context, Land& land, uint32_t& city);
// the top of all there is over each place, in the same way, with what COVER_HLSL reads it by
struct Cover {
    float middle[2], size;
    float known;
};
gpu::Picture* Tops(gpu::RenderContext& context, Cover& cover);
// low_land::Place for places of the same land, as two floats
gpu::Picture* LowLand(gpu::RenderContext& context, Land& land);
void Reset();

constexpr float kNowhere = -500;
constexpr float kOver = 1.2f;  // metres over a place, less than which is the slope of its own ground

}  // namespace city_shape

// `tops` is a Texture2D<float4> with Tops(). True where no rain falls, by a place in the world
#define COVER_CONSTANTS "float2 cover_middle; float cover_size; float cover_known;"
#define COVER_HLSL \
    R"(
bool Covered(float3 at) {
    if (cover_known <= 0) return false;
    float2 there = (at.xz - cover_middle) / cover_size + 0.5;
    if (any(there < 0) || any(there >= 1)) return false;
    uint wide, tall;
    tops.GetDimensions(wide, tall);
    return tops.Load(int3(there * wide, 0)).r > at.y + 1.2;
}
)"
