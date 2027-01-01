#pragma once
#include <cstdint>
#include <string>

// The graphics card the renderer takes, as Vulkan tells it
namespace graphics_card {

struct Card {
    std::string name;       // empty without Vulkan
    uint32_t vendor = 0;    // of PCI
    uint64_t memory = 0;    // of its own, 0 for one inside the processor
    uint64_t shared = 0;    // of the computer's
    bool software = false;  // the processor draws
    bool rays = false;      // ray queries
    bool enough = false;    // Vulkan 1.3
};
const Card& Get();  // asked once, any thread

}  // namespace graphics_card
