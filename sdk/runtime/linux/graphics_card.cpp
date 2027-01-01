#include "linux/graphics_card.h"

#include <dlfcn.h>
#include <vulkan/vulkan.h>

#include <cstring>
#include <vector>

namespace graphics_card {

namespace {

// apart from the renderer's: no state of its own is touched
Card Ask() {
    Card found;
    void* library = dlopen("libvulkan.so.1", RTLD_LAZY | RTLD_LOCAL);
    auto get = library ? reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(library, "vkGetInstanceProcAddr")) : nullptr;
    if (!get) return found;
    auto create = reinterpret_cast<PFN_vkCreateInstance>(get(nullptr, "vkCreateInstance"));
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo = &app;
    VkInstance instance;
    if (!create || create(&info, nullptr, &instance) != VK_SUCCESS) return found;
#define GET(name) auto name = reinterpret_cast<PFN_##name>(get(instance, #name))
    GET(vkEnumeratePhysicalDevices);
    GET(vkGetPhysicalDeviceProperties);
    GET(vkGetPhysicalDeviceMemoryProperties);
    GET(vkEnumerateDeviceExtensionProperties);
    GET(vkDestroyInstance);
#undef GET
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(instance, &count, nullptr);
    std::vector<VkPhysicalDevice> cards(count);
    vkEnumeratePhysicalDevices(instance, &count, cards.data());
    int best = -1;
    for (VkPhysicalDevice card : cards) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(card, &p);
        int rank = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 2 : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ? 0 : 1;
        if (rank <= best) continue;
        best = rank;
        found = {.name = p.deviceName, .vendor = p.vendorID, .software = rank == 0, .enough = p.apiVersion >= VK_API_VERSION_1_3};
        VkPhysicalDeviceMemoryProperties m;
        vkGetPhysicalDeviceMemoryProperties(card, &m);
        for (uint32_t i = 0; i < m.memoryHeapCount; i++)
            (m.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT && rank == 2 ? found.memory : found.shared) += m.memoryHeaps[i].size;
        uint32_t n = 0;
        vkEnumerateDeviceExtensionProperties(card, nullptr, &n, nullptr);
        std::vector<VkExtensionProperties> all(n);
        vkEnumerateDeviceExtensionProperties(card, nullptr, &n, all.data());
        for (const VkExtensionProperties& e : all) found.rays |= !std::strcmp(e.extensionName, VK_KHR_RAY_QUERY_EXTENSION_NAME);
    }
    vkDestroyInstance(instance, nullptr);
    return found;
}

}  // namespace

const Card& Get() {
    static const Card card = Ask();
    return card;
}

}  // namespace graphics_card
