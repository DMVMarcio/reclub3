#pragma once
#include <string>

#include "game/scene.h"
#include "gpu/render_hooks.h"

namespace foliage {

constexpr uint32_t kVariant = 16;  // of vertex and pixel shaders, for the trees that are ours

bool Watched();  // whether trees are to be found: to be made ours, or for lights to see their crowns by
void SendBegin(const scene::Camera& camera);

void Begin(const gpu::State& state, const float* values, uint32_t count);
void Draw(const gpu::State& state, gpu::Assembled& geometry);  // before every draw: changes a tree's vertices
void EndView();
void Reset();

// of the draw that Draw has just seen
uint32_t Variant();
std::string Vertex(std::string hlsl);
std::string Pixel(std::string hlsl);
void Constants(float (*registers)[4]);

}  // namespace foliage
