#pragma once
#include <cstdint>

#include "gpu/render_hooks.h"

// Which of the game's pictures a draw uses, whatever its place in memory: the key of its first level, as
// texturedumper::Key and tools/pictures.py have it.
namespace picture_key {

// on the game's thread; 0 for none
uint64_t Of(const gpu::State& state, uint32_t stage);

}  // namespace picture_key
