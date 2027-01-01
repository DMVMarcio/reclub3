#include "launcher/linux/canvas_card.h"

#include <backends/imgui_impl_vulkan.h>

#include <algorithm>
#include <cstring>
#include <iterator>

#include "core/log.h"
#include "linux/vulkan_window.h"

namespace launcher::canvas {

using namespace vulkan;

namespace {

constexpr VkImageSubresourceRange kAll{VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, 1};
HWND g_window = nullptr;

void Turn(VkCommandBuffer list, VkImage image, VkImageLayout from, VkImageLayout to,
          const VkImageSubresourceRange& part = kAll) {
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = part;
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    d.imageMemoryBarrierCount = 1;
    d.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(list, &d);
}

bool MakeLetters() {
    ImGui_ImplVulkan_InitInfo ii{};
    ii.Instance = g.instance;
    ii.PhysicalDevice = g.card;
    ii.Device = g.device;
    ii.QueueFamily = g.family;
    ii.Queue = g.queue;
    ii.DescriptorPool = g.sets;
    ii.MinImageCount = ii.ImageCount = kFrames;
    ii.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    ii.UseDynamicRendering = true;
    ii.PipelineRenderingCreateInfo = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    ii.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    ii.PipelineRenderingCreateInfo.pColorAttachmentFormats = &kFormat;
    return ImGui_ImplVulkan_LoadFunctions(Function, nullptr) && ImGui_ImplVulkan_Init(&ii);
}

void DropShown() {
    for (Shown& s : g.shown) {
        vkDestroyImageView(g.device, s.view, nullptr);
        vkDestroySemaphore(g.device, s.drawn, nullptr);
    }
    g.shown.clear();
}

bool MakeChain() {
    vkDeviceWaitIdle(g.device);
    DropShown();
    VkSurfaceCapabilitiesKHR can;
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(g.card, g.surface, &can) != VK_SUCCESS) return false;
    RECT inside{};
    GetClientRect(g_window, &inside);
    g.size = can.currentExtent;
    if (g.size.width == ~0u) g.size = {uint32_t(inside.right), uint32_t(inside.bottom)};  // Wayland leaves it to us
    if (!g.size.width || !g.size.height) return false;
    const VkSwapchainKHR before = g.chain;
    VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    ci.surface = g.surface;
    ci.minImageCount = std::max(can.minImageCount, 3u);
    if (can.maxImageCount) ci.minImageCount = std::min(ci.minImageCount, can.maxImageCount);
    ci.imageFormat = kFormat;
    ci.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    ci.imageExtent = g.size;
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    ci.preTransform = can.currentTransform;
    ci.compositeAlpha = can.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                            ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                            : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    ci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    ci.clipped = VK_TRUE;
    ci.oldSwapchain = before;
    const VkResult made = vkCreateSwapchainKHR(g.device, &ci, nullptr, &g.chain);
    if (before) vkDestroySwapchainKHR(g.device, before, nullptr);
    if (made != VK_SUCCESS) {
        g.chain = VK_NULL_HANDLE;
        LOGE("launcher: no pictures for the window (%d)", int(made));
        return false;
    }
    uint32_t count = 0;
    vkGetSwapchainImagesKHR(g.device, g.chain, &count, nullptr);
    std::vector<VkImage> images(count);
    vkGetSwapchainImagesKHR(g.device, g.chain, &count, images.data());
    for (VkImage image : images) {
        Shown s{image, VK_NULL_HANDLE, VK_NULL_HANDLE};
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = kFormat;
        view.subresourceRange = kAll;
        vkCreateImageView(g.device, &view, nullptr, &s.view);
        VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        vkCreateSemaphore(g.device, &semaphore, nullptr, &s.drawn);
        g.shown.push_back(s);
    }
    g.stale = false;
    return true;
}

// what a new picture takes, waited for: it happens a few times in the life of the window
template <class Work>
void Once(const Work& work) {
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.queueFamilyIndex = g.family;
    VkCommandPool pool;
    vkCreateCommandPool(g.device, &pi, nullptr, &pool);
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = pool;
    ai.commandBufferCount = 1;
    VkCommandBuffer list;
    vkAllocateCommandBuffers(g.device, &ai, &list);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    vkBeginCommandBuffer(list, &bi);
    work(list);
    vkEndCommandBuffer(list);
    VkCommandBufferSubmitInfo cb{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    cb.commandBuffer = list;
    VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    si.commandBufferInfoCount = 1;
    si.pCommandBufferInfos = &cb;
    vkQueueSubmit2(g.queue, 1, &si, VK_NULL_HANDLE);
    vkDeviceWaitIdle(g.device);
    vkDestroyCommandPool(g.device, pool, nullptr);
}

// each level half of the one before
void MakeLevels(VkCommandBuffer list, VkImage image, uint32_t width, uint32_t height, uint32_t levels) {
    for (uint32_t i = 1; i < levels; i++) {
        Turn(list, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
             {VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 1, 0, 1});
        const auto side = [](uint32_t whole, uint32_t level) { return int32_t(std::max(whole >> level, 1u)); };
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 0, 1};
        blit.srcOffsets[1] = {side(width, i - 1), side(height, i - 1), 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1};
        blit.dstOffsets[1] = {side(width, i), side(height, i), 1};
        vkCmdBlitImage(list, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       1, &blit, VK_FILTER_LINEAR);
    }
    Turn(list, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
         {VK_IMAGE_ASPECT_COLOR_BIT, levels - 1, 1, 0, 1});
    if (levels > 1)
        Turn(list, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
             {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels - 1, 0, 1});
}

}  // namespace

bool Open(void* window) {
    g_window = static_cast<HWND>(window);
    if (!OpenCard(g_window)) return false;
    g.letters = MakeLetters();
    return g.letters;
}

void Close() {
    if (g.device) {
        vkDeviceWaitIdle(g.device);
        while (!g.textures.empty()) Drop(*g.textures.begin());
        if (g.letters) ImGui_ImplVulkan_Shutdown();
        DropShown();
        if (g.chain) vkDestroySwapchainKHR(g.device, g.chain, nullptr);
        for (Frame& f : g.frames) {
            vkDestroyCommandPool(g.device, f.pool, nullptr);
            vkDestroyFence(g.device, f.done, nullptr);
            vkDestroySemaphore(g.device, f.there, nullptr);
        }
        vkDestroySampler(g.device, g.sampler, nullptr);
        vkDestroyDescriptorPool(g.device, g.sets, nullptr);
        vkDestroyDevice(g.device, nullptr);
    }
    if (g.surface) vkDestroySurfaceKHR(g.instance, g.surface, nullptr);
    if (g.instance) vkDestroyInstance(g.instance, nullptr);
    g = State{};
}

void Resized() { g.stale = true; }

bool Begin() {
    if (!g.device || ((g.stale || !g.chain) && !MakeChain())) return false;
    Frame& f = Now();
    vkWaitForFences(g.device, 1, &f.done, VK_TRUE, UINT64_MAX);
    const VkResult got = vkAcquireNextImageKHR(g.device, g.chain, UINT64_MAX, f.there, VK_NULL_HANDLE, &g.image);
    if (got == VK_ERROR_OUT_OF_DATE_KHR) {
        g.stale = true;
        return false;
    }
    if (got != VK_SUCCESS && got != VK_SUBOPTIMAL_KHR) {
        g.lost = got == VK_ERROR_DEVICE_LOST;
        return false;
    }
    vkResetFences(g.device, 1, &f.done);
    vkResetCommandPool(g.device, f.pool, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    vkBeginCommandBuffer(f.list, &bi);
    Turn(f.list, g.shown[g.image].image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    VkRenderingAttachmentInfo to{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    to.imageView = g.shown[g.image].view;
    to.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    to.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    to.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    to.clearValue.color = {{0, 0, 0, 1}};
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea.extent = g.size;
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &to;
    vkCmdBeginRendering(f.list, &ri);
    return true;
}

void ForgetLetters() {
    vkDeviceWaitIdle(g.device);
    ImGui_ImplVulkan_DestroyFontsTexture();
}

void NewFrame() { ImGui_ImplVulkan_NewFrame(); }

bool End() {
    Frame& f = Now();
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), f.list);
    vkCmdEndRendering(f.list);
    const Shown& s = g.shown[g.image];
    Turn(f.list, s.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    vkEndCommandBuffer(f.list);
    VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO}, tell = wait;
    wait.semaphore = f.there;
    wait.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    tell.semaphore = s.drawn;
    tell.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkCommandBufferSubmitInfo cb{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    cb.commandBuffer = f.list;
    VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    si.waitSemaphoreInfoCount = si.signalSemaphoreInfoCount = si.commandBufferInfoCount = 1;
    si.pWaitSemaphoreInfos = &wait;
    si.pSignalSemaphoreInfos = &tell;
    si.pCommandBufferInfos = &cb;
    if (vkQueueSubmit2(g.queue, 1, &si, f.done) == VK_ERROR_DEVICE_LOST) g.lost = true;
    VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    pi.waitSemaphoreCount = pi.swapchainCount = 1;
    pi.pWaitSemaphores = &s.drawn;
    pi.pSwapchains = &g.chain;
    pi.pImageIndices = &g.image;
    const VkResult shown = vkQueuePresentKHR(g.queue, &pi);
    if (shown == VK_ERROR_OUT_OF_DATE_KHR || shown == VK_SUBOPTIMAL_KHR) g.stale = true;
    if (shown == VK_ERROR_DEVICE_LOST) g.lost = true;
    g.frame++;
    return !g.lost;
}

Picture Upload(const uint32_t* pixels, uint32_t width, uint32_t height, bool smaller) {
    uint32_t levels = 1;
    while (smaller && std::max(width, height) >> levels) levels++;
    auto* made = new Texture;
    g.textures.insert(made);
    std::shared_ptr<void> held(made, [](void* p) {
        Drop(static_cast<Texture*>(p));
        delete static_cast<Texture*>(p);
    });
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = kFormat;
    ci.extent = {width, height, 1};
    ci.mipLevels = levels;
    ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (vkCreateImage(g.device, &ci, nullptr, &made->image) != VK_SUCCESS) return {};
    VkMemoryRequirements need;
    vkGetImageMemoryRequirements(g.device, made->image, &need);
    made->memory = Allocate(need, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (!made->memory || vkBindImageMemory(g.device, made->image, made->memory, 0) != VK_SUCCESS) return {};
    Buffer from = MakeBuffer(VkDeviceSize(width) * height * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    if (!from.at) return {};
    std::memcpy(from.at, pixels, size_t(width) * height * 4);
    Once([&](VkCommandBuffer list) {
        Turn(list, made->image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {width, height, 1};
        vkCmdCopyBufferToImage(list, from.buffer, made->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        MakeLevels(list, made->image, width, height, levels);
    });
    Drop(from);
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image = made->image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = kFormat;
    view.subresourceRange = kAll;
    if (vkCreateImageView(g.device, &view, nullptr, &made->view) != VK_SUCCESS) return {};
    made->set = ImGui_ImplVulkan_AddTexture(g.sampler, made->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    return {ImTextureID(made->set), std::move(held)};
}

}  // namespace launcher::canvas
