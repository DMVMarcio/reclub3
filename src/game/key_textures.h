#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

#include "gpu/texture.h"

// Pictures of keys as textures of the console, by the control they press, or of the controller's own buttons while the
// player uses that. For the game's thread that draws. Each is made when first asked for, and again when it changes.
namespace key_textures {

// Takes the memory for these controls' caps. A city leaves none of the console's 64 MB, so before the first one
void Reserve(std::span<const size_t> shown);

// a D3DTexture with the key's cap or the button, square; 0 when no key presses the control
uint32_t Cap(size_t control);

// a copy of the HUD's box that asks for the Back button, with the key or a PlayStation's button there; 0 as above
uint32_t MessageBox(const gpu::TextureDesc& original, uint64_t hash);
bool IsMessageBox(uint64_t hash);  // of the original's pixels, in any language

}  // namespace key_textures
