#pragma once
#include <optional>

#include "game/scene.h"
#include "xdk/hle.h"

// What the game knows of the city's solid shapes.
namespace city_rays {

struct Hit {
    scene::Vec3 place, normal;
};

struct Filter {
    uint32_t but = 0;       // a body left out, or 0
    uint32_t what = 0x100;  // kinds, as the game asks for the ground under people
    uint8_t too = 1;
};

// the first of them between two points
std::optional<Hit> Between(X86Context& ctx, const scene::Vec3& from, const scene::Vec3& to, const Filter& filter = {});

}  // namespace city_rays
