#pragma once
#include <vector>

#include "gpu/state.h"

// The race's gauges with our finer pictures of them, or with a scale in kilometres.
namespace gauges {

// around each draw of the game, on its thread: Draw may change the state's texture, Drawn puts it back
// vertices: the draw's own, stride bytes each, or none
void Draw(gpu::State& state, const std::vector<uint32_t>* vertices, uint32_t stride);
void Drawn(gpu::State& state);

void SetHeight(uint32_t pixels);  // of the picture drawn to; any thread

}  // namespace gauges
