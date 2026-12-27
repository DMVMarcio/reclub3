#pragma once
#include "game/scene.h"
#include "gpu/render_hooks.h"

namespace foliage {

bool Wanted();
void SendBegin(const scene::Camera& camera);
void Send();

void Begin(const gpu::State& state, const float* values, uint32_t count);
void Collect(const gpu::State& state, const gpu::Assembled& geometry);
void Draw(gpu::RenderContext& context, const gpu::State& state);
void EndView();
void Reset();

}  // namespace foliage
