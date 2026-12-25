#pragma once
#include <cstdint>
#include <vector>

#include "gpu/state.h"

// While the player uses the keyboard, the game's prompts show keys in place of the controller's buttons. With a
// controller, those it has.
namespace key_prompts {

// around each draw of the game, on its thread: Draw may change the state and the vertices given in the call, or leave
// the draw out by false; Drawn puts the state back
bool Draw(gpu::State& state, std::vector<uint32_t>* vertices, uint32_t stride);
void Drawn(gpu::State& state);

}  // namespace key_prompts
