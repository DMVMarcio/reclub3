#pragma once
#include <cstdint>

#include "gpu/texturedumper.h"
#include "menu/key_cap.h"

// The pages of the game's fonts, those of its texts and those of its menus' movies, as large as the picture asks for.
namespace font_pages {

bool Wants(uint64_t key, const gpu::TextureDesc& d);
// Out of the texture. None leaves it, one of another kind of picture
gpu::texturedumper::Lookup Make(uint64_t key, gpu::texturedumper::Image& image);

// A page of a font that had its signs of buttons taken out: its letters drawn finer, or as a graphics card shows it larger when that is off. The first
// asks return false (game/redrawing.h)
bool Enlarge(uint64_t key, const gpu::texturedumper::Image& page, uint32_t finer, key_cap::Picture& out);

}  // namespace font_pages
