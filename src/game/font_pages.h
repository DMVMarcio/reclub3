#pragma once
#include <cstdint>

#include "gpu/texturedumper.h"
#include "menu/key_cap.h"

// The pages of the game's fonts, those of its texts and those of its menus' movies, as large as the picture asks for.
namespace font_pages {

bool Wants(const gpu::TextureDesc& d);
// Out of the texture. None leaves it, one of another kind of picture
gpu::texturedumper::Lookup Make(uint64_t key, gpu::texturedumper::Image& image);

// How many of our pixels one of the game's takes. Ours have no smaller copies, which the game's draws would not ask
// for: as fine as the picture shows them, no finer
uint32_t Finer();

// Any page of a font: its letters drawn finer, or as a graphics card shows it larger when that is off. Drawing takes
// longer than a frame has, so it happens on a thread of its own and the first asks return false
bool Enlarge(uint64_t key, const gpu::texturedumper::Image& page, uint32_t finer, key_cap::Picture& out);

// a picture of ours in place of the texture
void Keep(gpu::texturedumper::Image& image, key_cap::Picture&& picture);

}  // namespace font_pages
