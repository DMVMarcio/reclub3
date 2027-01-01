#pragma once
#include <atomic>
#include <mutex>
#include <vector>

#include "gpu/frame_pacer.h"
#include "gpu/vulkan_api.h"

namespace gpu {

// the pictures are VkImages, as large as the window's and laid out to copy from
class VulkanPacer final : public FramePacer {
public:
    struct Window {
        VkSwapchainKHR swapchain;  // the pacer's alone while there is one
        std::vector<VkImage> images;
        uint32_t w, h;
    };
    // shared: held for each use of the queue, where the device has none to spare for the pacer; else null.
    // drawn: the renderer's timeline
    VulkanPacer(VkDevice device, uint32_t family, VkQueue queue, std::mutex* shared, Window window, VkSemaphore drawn);
    ~VulkanPacer() override;  // after the device is idle

    bool Ready() const { return ready_; }
    VkSemaphore Done() const { return timeline_; }
    bool Stale() const { return stale_; }  // the swap chain is to be made again
    bool Lost() const { return lost_; }

private:
    struct Slot {
        VkCommandBuffer list = VK_NULL_HANDLE;
        VkSemaphore acquired = VK_NULL_HANDLE;
        uint64_t done = 0;
    };

    bool IsDrawn(uint64_t value) override;
    void WaitDrawn(uint64_t value) override { Wait(drawn_, value); }
    void QueueAfter(uint64_t value) override { after_ = value; }
    void Put(void* image, const Group& group) override;
    void Idle() override { Wait(timeline_, puts_); }

    bool Make(uint32_t family);
    void Wait(VkSemaphore timeline, uint64_t value);
    void Record(VkCommandBuffer list, VkImage from, VkImage to);

    VkDevice device_;
    VkQueue queue_;
    std::mutex* shared_;
    Window window_;
    VkSemaphore drawn_, timeline_ = VK_NULL_HANDLE;
    VkCommandPool pool_ = VK_NULL_HANDLE;
    std::array<Slot, 2 * kMost> slots_{};
    std::vector<VkSemaphore> copied_;  // by image of the window, waited by its present
    uint64_t after_ = 0;
    bool ready_ = false;
    std::atomic<bool> stale_{false}, lost_{false};
};

}  // namespace gpu
