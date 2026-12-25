#pragma once
#include <cstdint>

#include "gpu/texturedumper.h"
#include "menu/key_cap.h"
#include "menu/planes.h"

// Textures of the game drawn anew, larger, on threads of their own: one takes longer than a frame has.
namespace redrawing {

// How many of our pixels one of the game's takes. Ours have no smaller copies, which the game's draws would not ask
// for: as fine as the picture shows them, no finer
uint32_t Finer();

// what draws one, on one of those threads
using Draw = std::vector<uint32_t> (*)(const planes::Page& page, int finer);

// Asked again until it is done; false until then. Another picture needs another key
bool Done(uint64_t key, const gpu::texturedumper::Image& page, uint32_t finer, Draw draw, key_cap::Picture& out,
          const std::vector<planes::Box>& parts = {});

// a picture of ours in place of the texture
void Keep(gpu::texturedumper::Image& image, key_cap::Picture&& picture);

}  // namespace redrawing
