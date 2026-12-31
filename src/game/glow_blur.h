#pragma once
#include "gpu/render_hooks.h"
#include "xdk/hle.h"

// The game's glow at the console's size, with one pass for each direction of its blur.
namespace glow_blur {

// game thread, for each rectangle the game is about to draw: true when a pass draws it instead
bool Takes(X86Context& ctx);
void SendBegin(X86Context& ctx);  // around the game's drawing of it
void SendEnd(X86Context& ctx);

// render thread: the pictures that it is made in are copies of their own meanwhile, as the game has others there too
void Making(bool on);
bool Mine(const gpu::Surface& surface);  // about to be drawn to
bool Reads(uint32_t data);               // the same, once drawn to
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);

}  // namespace glow_blur
