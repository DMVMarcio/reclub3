#pragma once
#include <array>
#include <cstdint>

#include "game/scene.h"
#include "kernel/kernel.h"

// The city's moving parts as the game keeps them: a list of groups, each with a list of things to draw.
namespace city_parts {

enum Part : uint32_t { kTraffic = 5, kTrains = 6, kRaceCars = 10 };

inline scene::Vec3 Read(uint32_t va) {
    return {kernel::G<float>(va), kernel::G<float>(va + 4), kernel::G<float>(va + 8)};
}

// every drawing of a kind, told by its vtable, in the part when it is shown
template <typename F>
void ForEach(Part part, uint32_t vtable, F&& each) {
    constexpr uint32_t kParts = 0x507104, kShown = 0x10;
    constexpr uint32_t kFirstGroup = 0xC, kNextGroup = 0x18, kFirstDrawing = 0x1C, kNextDrawing = 0x8;
    uint32_t parts = kernel::R32(kParts), at = parts ? kernel::R32(parts + part * 4) : 0;
    if (!at || !kernel::G<uint8_t>(at + kShown)) return;
    for (uint32_t group = kernel::R32(at + kFirstGroup); group; group = kernel::R32(group + kNextGroup)) {
        for (uint32_t it = kernel::R32(group + kFirstDrawing); it; it = kernel::R32(it + kNextDrawing)) {
            if (kernel::R32(it) == vtable) each(it);
        }
    }
}

}  // namespace city_parts
