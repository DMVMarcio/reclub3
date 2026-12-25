#pragma once
#include <cstdint>

#include "gpu/texturedumper.h"

// The game's pictures of the controller's buttons drawn anew: sharp, and as on a PlayStation controller when the player
// has one (input/pad_signs.h): the small pictures of its menus, and the signs on the pages of its font.
namespace button_pictures {

uint32_t Version();  // changes with what they show, below 4
bool Wants(uint64_t key);
gpu::texturedumper::Lookup Make(uint64_t key, gpu::texturedumper::Image& image);  // out of the texture

}  // namespace button_pictures
