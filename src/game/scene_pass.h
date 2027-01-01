#pragma once
#include <cstdint>

#include "game/scene.h"
#include "gpu/render_hooks.h"

// The race's picture drawn in targets of its own, smaller or with room past white, and brought to the console's before
// the display goes over it.
namespace scene_pass {

// game thread
bool Wanted();
bool Drawing();  // between the two below
void SendBegin(const scene::Camera& camera);
void SendSolid();  // all that hides what is behind it is drawn
void SendEnd();
void BeforeDraw(gpu::State& state);  // textures keep the detail the whole picture has room for
void AfterDraw(gpu::State& state);

// render thread
void Begin(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
void KeepSolid(gpu::RenderContext& context, const gpu::State& state);
void End(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
bool Mine(uint32_t data);  // a surface of the scene, by its physical address, while it is drawn
void MakeTarget(bool depth, float& scale, uint32_t& samples, DXGI_FORMAT& format);  // of one of those
void Shift(float view[4], bool flat);  // a draw's viewport, moved a little each frame but for flat pictures
bool Changed();                        // the settings, since the last call: its targets have another size
void Reset(gpu::RenderContext& context);
void Stopping();  // the renderer is about to go

}  // namespace scene_pass
