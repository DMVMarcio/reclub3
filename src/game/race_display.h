#pragma once
#include <cstdint>

#include "gpu/render_hooks.h"

struct tagRECT;

// The race's display, drawn by the game for its own picture, put where the player wants it: not stretched with the
// picture, of another size, nearer to the sides.
namespace race_display {

// render thread
void Place(const float* values, uint32_t count);  // of the part about to be drawn (scene::kDisplayPart)
void Viewport(const gpu::TargetBase& target, float view[4], tagRECT& scissor);
bool Drawing();  // a part of the display

// the game's thread: the rects a clear covers, moved with the part being drawn
const uint8_t* Clear(const gpu::State& state, uint32_t flags, uint32_t& count, const uint8_t* rects);

}  // namespace race_display
