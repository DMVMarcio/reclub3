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

// a pointer that was filled in: the game's allocator marks fresh memory
inline bool Filled(uint32_t pointer) { return pointer && pointer != 0xCDCDCDCD; }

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

// every prop of the city: they lie in lists, one for each cell of its grid and the first for those of none
template <typename F>
void ForEachProp(F&& each) {
    constexpr uint32_t kCity = 0x50715C, kParts = 0x507104, kProps = 4, kColumns = 0x4D4, kRows = 0x4D8;
    constexpr uint32_t kCells = 0x28, kNextProp = 0x8;
    uint32_t city = kernel::R32(kCity), parts = kernel::R32(kParts),
             props = parts ? kernel::R32(parts + kProps * 4) : 0;
    uint32_t cells = props ? kernel::R32(props + kCells) : 0;
    if (!city || !Filled(cells)) return;
    const uint32_t count = kernel::R32(city + kColumns) * kernel::R32(city + kRows) + 1;
    for (uint32_t i = 0; i < count; i++) {
        for (uint32_t prop = kernel::R32(cells + i * 4); Filled(prop); prop = kernel::R32(prop + kNextProp)) each(prop);
    }
}

}  // namespace city_parts
