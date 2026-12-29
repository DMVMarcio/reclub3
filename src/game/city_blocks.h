#pragma once
#include <cstdint>

#include "kernel/kernel.h"
#include "kernel/memory.h"

// The city's blocks, which never move, as the game keeps them: a list of them all, seen or not. Game thread only.
namespace city_blocks {

constexpr uint32_t kCity = 0x50715C, kBlocks = 0x1C;         // the city, and in it what holds its blocks
constexpr uint32_t kCount = 0x4, kList = 0x8;                // in that
constexpr uint32_t kPlaced = 0x44E79C, kInPlace = 0x44E73C;  // vtables of a block with a matrix of its own, and without
constexpr uint32_t kDraw = 0x10;                             // in them: thiscall(phase)
constexpr uint32_t kDetail = 0xC, kPhases = 0xF, kModel = 0x10,
                   kMatrix = 0x20;                                  // in a block; a detail of 0 is the most
constexpr uint32_t kMiddle = 0x2C, kAround = 0x38, kShapes = 0x3C;  // in a model: a point, the metres around it, and
constexpr uint32_t kShapeCount = 10;                                // five shapes for each of its two details
constexpr uint32_t kMost = 0x4000;                                  // more blocks than any city has

struct List {
    uint32_t at = 0, count = 0;
};
inline List All() {
    constexpr uint32_t kCached = 0x80000000;
    const auto valid = [](uint32_t p) {
        const uint32_t phys = p & ~kCached;
        return p && !(p & 3) && phys >= 0x10000u && phys < mem::kPhysicalSize;
    };
    uint32_t city = kernel::R32(kCity);
    if (!valid(city)) return {};
    uint32_t blocks = kernel::R32(city + kBlocks);
    if (!valid(blocks)) return {};
    List all{kernel::R32(blocks + kList), kernel::R32(blocks + kCount)};
    return valid(all.at) && all.count <= kMost ? all : List{};
}

inline bool Placed(uint32_t block) { return kernel::R32(block) == kPlaced; }

// The list is there before the blocks are, and some places of Tokyo's are never filled: what memory holds in these leads
// nowhere
inline bool Is(uint32_t block) {
    constexpr uint32_t kCached = 0x80000000;  // where the console sees its memory, besides 0
    const uint32_t phys = block & ~kCached;
    if (!block || (block & 3) || phys < 0x10000u || phys >= mem::kPhysicalSize) return false;
    return kernel::R32(block) == kPlaced || kernel::R32(block) == kInPlace;
}

// whether the game has the shape it would draw: the city comes from the disc bit by bit
inline bool Loaded(uint32_t block) {
    constexpr uint32_t kCached = 0x80000000;
    uint32_t model = kernel::R32(block + kModel);
    const uint32_t phys = model & ~kCached;
    if (!model || (model & 3) || phys < 0x10000u || phys >= mem::kPhysicalSize) return false;
    for (uint32_t i = 0; i < kShapeCount; i++)
        if (kernel::R32(model + kShapes + i * 4)) return true;
    return false;
}

}  // namespace city_blocks
