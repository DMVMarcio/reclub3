#pragma once
#include <cstdint>
#include <vector>

#include "gpu/state.h"

// The game's flat drawing on a picture wider than 16:9.
namespace wide_picture {

// before each draw of the game, on its thread, with the vertices given in the call
void Draw(gpu::State& state, std::vector<uint32_t>* vertices, uint32_t stride);
void Drawn(gpu::State& state);  // after it
bool Loading();                 // true while the loading screen thread (0x1B9D0) is active

}  // namespace wide_picture
