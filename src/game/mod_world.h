#pragma once
#include <array>
#include <cstdint>
#include <optional>

#include "game/scene.h"
#include "xdk/hle.h"

// The game as the scripts of mods see it: modding::World over the game's own structures.
namespace mod_world {

void Tick(X86Context& ctx,
          uint32_t stage);  // each turn of the main loop: the scripts, then what their objects run into

// the camera a script has set: across, up, back and place
std::optional<std::array<scene::Vec3, 4>> Camera();
void Seen(const scene::Camera& camera);  // the one of the picture being drawn

}  // namespace mod_world
