#pragma once
#include <cstdint>

#include "gpu/render_hooks.h"

// What the libraries that gather frames take, FSR 3 and DLSS alike, from Direct3D 12 or Vulkan.
namespace temporal {

// the renderer's own, null where there is none such library for it
struct Device {
    enum class Api { kNone, kD3D12, kVulkan } api = Api::kNone;
    void* device = nullptr;                         // ID3D12Device or VkDevice
    void *instance = nullptr, *physical = nullptr;  // Vulkan's alone
    explicit operator bool() const { return api != Api::kNone; }
    bool operator==(const Device&) const = default;
};

struct Size {
    uint32_t w, h;
    bool operator==(const Size&) const = default;
};

// readable by compute shaders, or writable in any order
struct Picture {
    void* image = nullptr;  // ID3D12Resource or VkImage
    void* view = nullptr;   // Vulkan's alone, as the format
    uint32_t format = 0;
    Size size{};
    bool written = false;
    explicit operator bool() const { return image; }
};

struct Frame {
    Device device;
    void* list;                     // ID3D12GraphicsCommandList or VkCommandBuffer
    Picture colour, depth, motion;  // depth reversed, motion in pixels to the last frame
    Picture passing;                // 0 to 1, how little of the last frames is of use, for what has no movement
    Picture output;                 // written
    Size from, to;
    float jitter[2];               // pixels to the right and down the scene was moved by
    float nearest, farthest, fov;  // metres, and radians from top to bottom
    float milliseconds;            // since the last one
    bool reset;                    // nothing in the last frame is of use
};

// render thread, as the renderer lends them
Device DeviceOf(gpu::RenderContext& context);
void* ListOf(gpu::RenderContext& context);
Picture PictureOf(gpu::RenderContext& context, gpu::Picture& picture, bool write);

}  // namespace temporal
