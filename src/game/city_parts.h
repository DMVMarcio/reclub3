#pragma once
#include <array>
#include <cstdint>

#include "core/log.h"
#include "game/scene.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

// The city's moving parts as the game keeps them: a list of groups, each with a list of things to draw.
namespace city_parts {

enum Part : uint32_t { kTraffic = 5, kTrains = 6, kRaceCars = 10 };

inline scene::Vec3 Read(uint32_t va) {
    return {kernel::G<float>(va), kernel::G<float>(va + 4), kernel::G<float>(va + 8)};
}

// a pointer that was filled in and points into valid guest RAM (allows byte-aligned strings)
inline bool Filled(uint32_t pointer) {
    constexpr uint32_t kCached = 0x80000000u;
    if (!pointer || pointer == 0xCDCDCDCDu) return false;
    const uint32_t phys = pointer & ~kCached;
    return phys >= 0x10000u && phys < mem::kPhysicalSize;
}

// a 4-byte aligned guest struct/object pointer inside valid RAM
inline bool ValidStruct(uint32_t pointer) { return (pointer & 3u) == 0 && Filled(pointer); }

inline void LogInvalidPointer(const char* where, uint32_t pointer, uint32_t extra = 0) {
    if (!pointer || pointer == 0xCDCDCDCDu) return;
    const uint32_t stage_mgr = kernel::R32(0x557ED0u);
    const uint32_t stage = ValidStruct(stage_mgr) ? kernel::R32(stage_mgr + 4) : 0xFFFFFFFFu;
    const uint32_t cfg = kernel::R32(0x53F2E0u);
    const uint32_t city = ValidStruct(cfg) ? kernel::R32(cfg) : 0xFFFFFFFFu;
    const uint32_t rules = kernel::R32(0x53F2D4u);
    LOG_FIRST(16, "city_parts: skipped invalid guest ptr 0x%08X in %s (extra=%u, stage=%u, city=%u, rules=%u)", pointer,
              where, extra, stage, city, rules);
}

// every drawing of a kind, told by its vtable, in the part when it is shown
template <typename F>
void ForEach(Part part, uint32_t vtable, F&& each) {
    constexpr uint32_t kParts = 0x507104, kShown = 0x10;
    constexpr uint32_t kFirstGroup = 0xC, kNextGroup = 0x18, kFirstDrawing = 0x1C, kNextDrawing = 0x8;
    constexpr uint32_t kMaxWalk = 4096;
    const uint32_t parts = kernel::R32(kParts);
    if (!ValidStruct(parts)) return;
    const uint32_t at = kernel::R32(parts + part * 4);
    if (!ValidStruct(at)) {
        LogInvalidPointer("ForEach.part", at, part);
        return;
    }
    if (!kernel::G<uint8_t>(at + kShown)) return;
    uint32_t groups_seen = 0;
    for (uint32_t group = kernel::R32(at + kFirstGroup); group && groups_seen < kMaxWalk;
         group = kernel::R32(group + kNextGroup), ++groups_seen) {
        if (!ValidStruct(group)) {
            LogInvalidPointer("ForEach.group", group, part);
            break;
        }
        uint32_t items_seen = 0;
        for (uint32_t it = kernel::R32(group + kFirstDrawing); it && items_seen < kMaxWalk;
             it = kernel::R32(it + kNextDrawing), ++items_seen) {
            if (!ValidStruct(it)) {
                LogInvalidPointer("ForEach.item", it, part);
                break;
            }
            if (kernel::R32(it) == vtable) each(it);
        }
    }
}

// every prop of the city: they lie in lists, one for each cell of its grid and the first for those of none
template <typename F>
void ForEachProp(F&& each) {
    constexpr uint32_t kCity = 0x50715C, kParts = 0x507104, kProps = 4, kColumns = 0x4D4, kRows = 0x4D8;
    constexpr uint32_t kCells = 0x28, kNextProp = 0x8;
    constexpr uint32_t kMaxCells = 0x10000u, kMaxWalk = 4096;
    const uint32_t city = kernel::R32(kCity), parts = kernel::R32(kParts);
    if (!ValidStruct(city) || !ValidStruct(parts)) return;
    const uint32_t props = kernel::R32(parts + kProps * 4);
    if (!ValidStruct(props)) return;
    const uint32_t cells = kernel::R32(props + kCells);
    if (!ValidStruct(cells)) {
        LogInvalidPointer("ForEachProp.cells", cells);
        return;
    }
    const uint32_t cols = kernel::R32(city + kColumns), rows = kernel::R32(city + kRows);
    if (cols > 256 || rows > 256) return;
    const uint32_t count = cols * rows + 1;
    if (count > kMaxCells) return;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t props_seen = 0;
        for (uint32_t prop = kernel::R32(cells + i * 4); prop && props_seen < kMaxWalk;
             prop = kernel::R32(prop + kNextProp), ++props_seen) {
            if (!ValidStruct(prop)) {
                LogInvalidPointer("ForEachProp.prop", prop, i);
                break;
            }
            each(prop);
        }
    }
}

}  // namespace city_parts
