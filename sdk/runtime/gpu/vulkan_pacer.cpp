#include "gpu/vulkan_pacer.h"

#include <utility>

#include "core/log.h"

namespace gpu {

VulkanPacer::VulkanPacer(VkDevice device, uint32_t family, VkQueue queue, std::mutex* shared, Window window,
                         VkSemaphore drawn)
    : device_(device), queue_(queue), shared_(shared), window_(std::move(window)), drawn_(drawn) {
    ready_ = Make(family);
    if (!ready_) LOGE("vulkan: nothing to show groups of frames with");
    Begin();
}

VulkanPacer::~VulkanPacer() {
    End();
    for (Slot& s : slots_) vkDestroySemaphore(device_, s.acquired, nullptr);
    for (VkSemaphore s : copied_) vkDestroySemaphore(device_, s, nullptr);
    vkDestroyCommandPool(device_, pool_, nullptr);
    vkDestroySemaphore(device_, timeline_, nullptr);
}

bool VulkanPacer::Make(uint32_t family) {
    VkSemaphoreTypeCreateInfo type{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
    type.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    const VkSemaphoreCreateInfo counted{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &type};
    const VkSemaphoreCreateInfo plain{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    if (vkCreateSemaphore(device_, &counted, nullptr, &timeline_) != VK_SUCCESS) return false;
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pi.queueFamilyIndex = family;
    if (vkCreateCommandPool(device_, &pi, nullptr, &pool_) != VK_SUCCESS) return false;
    for (Slot& s : slots_) {
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = pool_;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(device_, &ai, &s.list) != VK_SUCCESS ||
            vkCreateSemaphore(device_, &plain, nullptr, &s.acquired) != VK_SUCCESS) {
            return false;
        }
    }
    copied_.resize(window_.images.size());
    for (VkSemaphore& s : copied_)
        if (vkCreateSemaphore(device_, &plain, nullptr, &s) != VK_SUCCESS) return false;
    return true;
}

bool VulkanPacer::IsDrawn(uint64_t value) {
    uint64_t now = 0;
    vkGetSemaphoreCounterValue(device_, drawn_, &now);
    return now >= value;
}

void VulkanPacer::Wait(VkSemaphore timeline, uint64_t value) {
    if (lost_ || !timeline) return;
    VkSemaphoreWaitInfo wi{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
    wi.semaphoreCount = 1;
    wi.pSemaphores = &timeline;
    wi.pValues = &value;
    if (vkWaitSemaphores(device_, &wi, UINT64_MAX) == VK_ERROR_DEVICE_LOST) lost_ = true;
}

void VulkanPacer::Record(VkCommandBuffer list, VkImage from, VkImage to) {
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(list, &bi);
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;  // where the acquired image is waited for
    b.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = to;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.imageMemoryBarrierCount = 1;
    di.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(list, &di);
    VkImageCopy c{};
    c.srcSubresource = c.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    c.extent = {window_.w, window_.h, 1};
    vkCmdCopyImage(list, from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    b.dstStageMask = VK_PIPELINE_STAGE_2_NONE;
    b.dstAccessMask = VK_ACCESS_2_NONE;
    b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    vkCmdPipelineBarrier2(list, &di);
    vkEndCommandBuffer(list);
}

void VulkanPacer::Put(void* image, const Group&) {
    if (!ready_ || lost_ || stale_) return;
    Slot& slot = slots_[size_t(puts_ % slots_.size())];
    Wait(timeline_, slot.done);
    uint32_t index = 0;
    VkResult r = vkAcquireNextImageKHR(device_, window_.swapchain, UINT64_MAX, slot.acquired, VK_NULL_HANDLE, &index);
    if (r != VK_SUCCESS) (r == VK_ERROR_DEVICE_LOST ? lost_ : stale_) = true;
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) return;
    Record(slot.list, static_cast<VkImage>(image), window_.images[index]);

    const VkPipelineStageFlags2 copy = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, all = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    const VkSemaphoreSubmitInfo waits[] = {
        {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, nullptr, slot.acquired, 0, copy, 0},
        {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, nullptr, drawn_, after_, copy, 0}};
    const VkSemaphoreSubmitInfo signals[] = {
        {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, nullptr, timeline_, slot.done = ++puts_, all, 0},
        {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, nullptr, copied_[index], 0, all, 0}};
    const VkCommandBufferSubmitInfo list{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, nullptr, slot.list, 0};
    VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    si.waitSemaphoreInfoCount = 2;
    si.pWaitSemaphoreInfos = waits;
    si.commandBufferInfoCount = 1;
    si.pCommandBufferInfos = &list;
    si.signalSemaphoreInfoCount = 2;
    si.pSignalSemaphoreInfos = signals;
    VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = &copied_[index];
    pi.swapchainCount = 1;
    pi.pSwapchains = &window_.swapchain;
    pi.pImageIndices = &index;
    std::unique_lock<std::mutex> hold;
    if (shared_) hold = std::unique_lock(*shared_);
    if (vkQueueSubmit2(queue_, 1, &si, VK_NULL_HANDLE) != VK_SUCCESS) {
        lost_ = true;
        return;
    }
    r = vkQueuePresentKHR(queue_, &pi);
    if (r != VK_SUCCESS) (r == VK_ERROR_DEVICE_LOST ? lost_ : stale_) = true;
}

}  // namespace gpu
