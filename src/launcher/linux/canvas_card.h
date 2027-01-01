#pragma once
// What the files of the launcher's drawing on Linux share: the card, the window's pictures, and Vulkan's functions
#include "launcher/canvas.h"

// before any Vulkan header
#include "gpu/vulkan_api.h"

#include <set>
#include <vector>

namespace launcher::canvas::vulkan {

constexpr uint32_t kFrames = 2;
constexpr VkFormat kFormat = VK_FORMAT_B8G8R8A8_UNORM;

// Functions of this window's own: the renderer's change with each device made, and its first question to the card is
// asked while the window is there. The last ones are what the renderer does without
#define CANVAS_FUNCTIONS(X)     \
    X(vkCreateFence)            \
    X(vkDestroyFence)           \
    X(vkWaitForFences)          \
    X(vkResetFences)            \
    X(vkCmdBlitImage)           \
    X(vkCmdBindDescriptorSets)  \
    X(vkAllocateDescriptorSets) \
    X(vkUpdateDescriptorSets)
#define DECLARE(name) extern PFN_##name name;
extern PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr;
VK_GLOBAL_FUNCTIONS(DECLARE)
VK_INSTANCE_FUNCTIONS(DECLARE)
VK_DEVICE_FUNCTIONS(DECLARE)
CANVAS_FUNCTIONS(DECLARE)
#undef DECLARE

struct Frame {
    VkCommandPool pool;
    VkCommandBuffer list;
    VkFence done;
    VkSemaphore there;  // the screen's picture
};
struct Shown {
    VkImage image;
    VkImageView view;
    VkSemaphore drawn;
};
struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* at = nullptr;
};
struct Texture {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
};

struct State {
    VkInstance instance = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkPhysicalDevice card = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t family = 0;
    VkSwapchainKHR chain = VK_NULL_HANDLE;
    VkExtent2D size{};
    std::vector<Shown> shown;
    Frame frames[kFrames]{};
    VkDescriptorPool sets = VK_NULL_HANDLE;
    VkSampler sampler = VK_NULL_HANDLE;
    uint32_t frame = 0, image = 0;
    bool stale = true, letters = false, lost = false;
    std::set<Texture*> textures;
};
extern State g;

inline Frame& Now() { return g.frames[g.frame % kFrames]; }
VkDeviceMemory Allocate(const VkMemoryRequirements& need, VkMemoryPropertyFlags want);
Buffer MakeBuffer(VkDeviceSize size, VkBufferUsageFlags use);
void Drop(Buffer& b);
void Drop(Texture* t);

bool OpenCard(HWND window);  // all of it but the window's pictures
// Vulkan 1.3 names the functions for drawing without a render pass, which ImGui asks for, without their ending
PFN_vkVoidFunction Function(const char* name, void*);

}  // namespace launcher::canvas::vulkan
