#pragma once
#include <cstdint>

#include "game/scene.h"
#include "gpu/render_hooks.h"

// The race's picture drawn smaller, in targets of its own, and enlarged before the display goes over it.
namespace scene_pass {

// game thread
bool Wanted();
void SendBegin(const scene::Camera& camera);
void SendEnd();
void BeforeDraw(gpu::State& state);  // textures keep the detail the whole picture has room for
void AfterDraw(gpu::State& state);

// render thread
void Begin(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
void End(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
bool Mine(uint32_t data);                          // a surface of the scene, by its physical address, while it is drawn
void MakeTarget(float& scale, uint32_t& samples);  // of one of those
void Shift(float view[4], bool flat);              // a draw's viewport, moved a little each frame but for flat pictures
bool Changed();                                    // the settings, since the last call: its targets have another size
void Reset(gpu::RenderContext& context);

}  // namespace scene_pass
