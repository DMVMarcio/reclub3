#pragma once
#include <cstddef>
#include <cstdint>

#include "gpu/texture.h"

// Pictures of keys as textures of the console, by the control they press. For the game's thread that draws. Each is made
// when first asked for, and again when the player gives the control another key.
namespace key_textures {

// a D3DTexture with the key's cap, square; 0 when no key presses the control
uint32_t Cap(size_t control);

// a copy of the HUD's box that asks for the Back button, with the key there; 0 as above
uint32_t MessageBox(const gpu::TextureDesc& original, uint64_t hash);
bool IsMessageBox(uint64_t hash);  // of the original's pixels, in any language

}  // namespace key_textures
