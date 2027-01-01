#include "launcher/linux/canvas_card.h"

#include <backends/imgui_impl_vulkan.h>

#include <dlfcn.h>

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>

#include "core/log.h"
#include "linux/vulkan_window.h"

namespace launcher::canvas::vulkan {

#define DEFINE(name) PFN_##name name = nullptr;
PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr = nullptr;
VK_GLOBAL_FUNCTIONS(DEFINE)
VK_INSTANCE_FUNCTIONS(DEFINE)
VK_DEVICE_FUNCTIONS(DEFINE)
CANVAS_FUNCTIONS(DEFINE)
#undef DEFINE
State g;

namespace {

#define LOAD(name) name = reinterpret_cast<PFN_##name>(vkGetInstanceProcAddr(instance, #name));
bool LoadFirst() {
    static void* library = dlopen("libvulkan.so.1", RTLD_LAZY | RTLD_LOCAL);
    if (library)
        vkGetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(library, "vkGetInstanceProcAddr"));
    if (!vkGetInstanceProcAddr) return false;
    constexpr VkInstance instance = VK_NULL_HANDLE;
    VK_GLOBAL_FUNCTIONS(LOAD)
    return vkCreateInstance && vkEnumerateInstanceVersion;
}
void LoadOfInstance(VkInstance instance){VK_INSTANCE_FUNCTIONS(LOAD)}
#undef LOAD
#define LOAD(name) name = reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(device, #name));
void LoadOfDevice(VkDevice device){// some may stay missing: the renderer asks for more than this window does
                                   VK_DEVICE_FUNCTIONS(LOAD) CANVAS_FUNCTIONS(LOAD)}
#undef LOAD

uint32_t MemoryType(uint32_t bits, VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties m;
    vkGetPhysicalDeviceMemoryProperties(g.card, &m);
    for (uint32_t i = 0; i < m.memoryTypeCount; i++)
        if (bits >> i & 1 && (m.memoryTypes[i].propertyFlags & want) == want) return i;
    return 0;
}

bool MakeInstance(HWND window) {
    uint32_t version = 0;
    if (!LoadFirst() || vkEnumerateInstanceVersion(&version) != VK_SUCCESS || version < VK_API_VERSION_1_3) {
        LOGE("launcher: no Vulkan 1.3");
        return false;
    }
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_3;
    const std::vector<const char*> extensions = WindowExtensions();
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &app;
    ci.enabledExtensionCount = uint32_t(extensions.size());
    ci.ppEnabledExtensionNames = extensions.data();
    if (vkCreateInstance(&ci, nullptr, &g.instance) != VK_SUCCESS) return false;
    LoadOfInstance(g.instance);
    return WindowSurface(g.instance, window, &g.surface);
}

// a queue that draws and shows, on a card with what is used here
bool Fits(VkPhysicalDevice card, uint32_t& family) {
    VkPhysicalDeviceProperties p;
    vkGetPhysicalDeviceProperties(card, &p);
    if (p.apiVersion < VK_API_VERSION_1_3) return false;
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(card, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(card, &count, families.data());
    for (family = 0; family < count; family++) {
        VkBool32 shows = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(card, family, g.surface, &shows);
        if (shows && families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT) return true;
    }
    return false;
}

bool MakeDevice() {
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(g.instance, &count, nullptr);
    std::vector<VkPhysicalDevice> cards(count);
    vkEnumeratePhysicalDevices(g.instance, &count, cards.data());
    // the launcher needs little: the card inside the processor before the dedicated one, which may stay asleep
    const auto rank = [](VkPhysicalDevice card) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(card, &p);
        return p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 0
               : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU          ? 2
                                                                      : 1;
    };
    std::ranges::stable_sort(cards, {}, rank);
    const auto found = std::ranges::find_if(cards, [](VkPhysicalDevice card) { return Fits(card, g.family); });
    if (found == cards.end()) {
        LOGE("launcher: no graphics card with Vulkan 1.3");
        return false;
    }
    g.card = *found;
    const float priority = 1;
    VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queue.queueFamilyIndex = g.family;
    queue.queueCount = 1;
    queue.pQueuePriorities = &priority;
    VkPhysicalDeviceVulkan13Features v13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    v13.dynamicRendering = v13.synchronization2 = VK_TRUE;
    const char* extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    VkDeviceCreateInfo ci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    ci.pNext = &v13;
    ci.queueCreateInfoCount = 1;
    ci.pQueueCreateInfos = &queue;
    ci.enabledExtensionCount = uint32_t(std::size(extensions));
    ci.ppEnabledExtensionNames = extensions;
    if (vkCreateDevice(g.card, &ci, nullptr, &g.device) != VK_SUCCESS) return false;
    LoadOfDevice(g.device);
    vkGetDeviceQueue(g.device, g.family, 0, &g.queue);
    return true;
}

bool MakeFrames() {
    for (Frame& f : g.frames) {
        VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pool.queueFamilyIndex = g.family;
        vkCreateCommandPool(g.device, &pool, nullptr, &f.pool);
        VkCommandBufferAllocateInfo list{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        list.commandPool = f.pool;
        list.commandBufferCount = 1;
        vkAllocateCommandBuffers(g.device, &list, &f.list);
        VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        vkCreateFence(g.device, &fence, nullptr, &f.done);
        VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        vkCreateSemaphore(g.device, &semaphore, nullptr, &f.there);
    }
    constexpr uint32_t kPictures = 64;
    const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kPictures},
                                          {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 8}};
    VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pool.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    pool.maxSets = kPictures + 8;
    pool.poolSizeCount = uint32_t(std::size(sizes));
    pool.pPoolSizes = sizes;
    VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.maxLod = VK_LOD_CLAMP_NONE;
    return vkCreateDescriptorPool(g.device, &pool, nullptr, &g.sets) == VK_SUCCESS &&
           vkCreateSampler(g.device, &sampler, nullptr, &g.sampler) == VK_SUCCESS;
}

}  // namespace

VkDeviceMemory Allocate(const VkMemoryRequirements& need, VkMemoryPropertyFlags want) {
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = need.size;
    ai.memoryTypeIndex = MemoryType(need.memoryTypeBits, want);
    VkDeviceMemory memory = VK_NULL_HANDLE;
    vkAllocateMemory(g.device, &ai, nullptr, &memory);
    return memory;
}

Buffer MakeBuffer(VkDeviceSize size, VkBufferUsageFlags use) {
    Buffer out;
    VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    ci.size = size;
    ci.usage = use;
    if (vkCreateBuffer(g.device, &ci, nullptr, &out.buffer) != VK_SUCCESS) return {};
    VkMemoryRequirements need;
    vkGetBufferMemoryRequirements(g.device, out.buffer, &need);
    out.memory = Allocate(need, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    vkBindBufferMemory(g.device, out.buffer, out.memory, 0);
    vkMapMemory(g.device, out.memory, 0, VK_WHOLE_SIZE, 0, &out.at);
    return out;
}

void Drop(Buffer& b) {
    vkDestroyBuffer(g.device, b.buffer, nullptr);
    vkFreeMemory(g.device, b.memory, nullptr);
    b = {};
}

void Drop(Texture* t) {
    if (!g.textures.erase(t)) return;
    vkDeviceWaitIdle(g.device);
    if (t->set) ImGui_ImplVulkan_RemoveTexture(t->set);
    vkDestroyImageView(g.device, t->view, nullptr);
    vkDestroyImage(g.device, t->image, nullptr);
    vkFreeMemory(g.device, t->memory, nullptr);
}

bool OpenCard(HWND window) {
    g = State{};
    return MakeInstance(window) && MakeDevice() && MakeFrames();
}

PFN_vkVoidFunction Function(const char* name, void*) {
    const std::string_view n(name);
    PFN_vkVoidFunction f = vkGetDeviceProcAddr(g.device, name);
    if (!f) f = vkGetInstanceProcAddr(g.instance, name);
    if (!f && n.ends_with("KHR")) f = vkGetDeviceProcAddr(g.device, std::string(n.substr(0, n.size() - 3)).c_str());
    return f;
}

}  // namespace launcher::canvas::vulkan
