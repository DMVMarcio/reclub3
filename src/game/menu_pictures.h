#pragma once
#include <cstdint>

#include "gpu/texturedumper.h"

// The icons, frames, logos and photographs of the game's menus and map, as large as the picture asks for.
namespace menu_pictures {

bool Wants(uint64_t key);
gpu::texturedumper::Lookup Make(uint64_t key, gpu::texturedumper::Image& image);  // out of the texture

}  // namespace menu_pictures
