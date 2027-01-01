#pragma once
#include "upscale/temporal.h"

// What differs between the two renderers for AMD's library, which is built for each (cmake/Upscalers.cmake)
#ifdef FFX_BACKEND_VK

#define FSR3_RENDERER fsr3_vulkan
#include <api/include/vk/ffx_api_vk.h>

#include <string_view>

#include "gpu/vulkan_api.h"

namespace FSR3_RENDERER::side {

// AMD's source calls what it finds, and some drivers find functions of extensions nobody turned on: the names it gives its
// work for debuggers, and markers of AMD's own. The renderer has none of those
inline PFN_vkVoidFunction VKAPI_CALL Function(VkDevice device, const char* name) {
    const std::string_view n = name;
    return n.ends_with("EXT") || n.ends_with("AMD") ? nullptr : gpu::vkGetDeviceProcAddr(device, name);
}

inline ffxCreateBackendVKDesc Backend(const temporal::Device& device) {
    ffxCreateBackendVKDesc d{};
    d.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
    d.deviceContext = {static_cast<VkDevice>(device.device), static_cast<VkPhysicalDevice>(device.physical), Function};
    return d;
}

inline FfxApiResource Resource(const temporal::Picture& p) {
    if (!p) return {};
    FfxApiResourceDescription d{};
    d.type = FFX_API_RESOURCE_TYPE_TEXTURE2D;
    d.format = ffxApiGetSurfaceFormatVK(VkFormat(p.format));
    d.width = p.size.w;
    d.height = p.size.h;
    d.depth = d.mipCount = 1;
    d.usage = p.written ? FFX_API_RESOURCE_USAGE_UAV : FFX_API_RESOURCE_USAGE_READ_ONLY;
    return ffxApiGetResourceVK(
        p.image, d, p.written ? FFX_API_RESOURCE_STATE_UNORDERED_ACCESS : FFX_API_RESOURCE_STATE_COMPUTE_READ);
}

inline bool RunsShaders(const temporal::Device& device) {
    if (!device.physical) return false;
    VkPhysicalDeviceFeatures2 has{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    gpu::vkGetPhysicalDeviceFeatures2(static_cast<VkPhysicalDevice>(device.physical), &has);
    return has.features.shaderStorageImageWriteWithoutFormat && has.features.shaderStorageImageExtendedFormats;
}

// its last pass reads the picture it has made, whose format is the screen's
inline bool MakesPictures(const temporal::Device& device) {
    if (!RunsShaders(device)) return false;
    VkPhysicalDeviceFeatures2 has{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    gpu::vkGetPhysicalDeviceFeatures2(static_cast<VkPhysicalDevice>(device.physical), &has);
    return has.features.shaderStorageImageReadWithoutFormat;
}

}  // namespace FSR3_RENDERER::side

#else

#define FSR3_RENDERER fsr3_d3d12
#include <d3d12.h>

#include <api/include/dx12/ffx_api_dx12.h>

namespace FSR3_RENDERER::side {

inline ffxCreateBackendDX12Desc Backend(const temporal::Device& device) {
    ffxCreateBackendDX12Desc d{};
    d.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
    d.device = static_cast<ID3D12Device*>(device.device);
    return d;
}

inline FfxApiResource Resource(const temporal::Picture& p) {
    return ffxApiGetResourceDX12(
        static_cast<ID3D12Resource*>(p.image),
        p.written ? FFX_API_RESOURCE_STATE_UNORDERED_ACCESS : FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
}

inline bool RunsShaders(const temporal::Device& of) {
    auto* device = static_cast<ID3D12Device*>(of.device);
    D3D12_FEATURE_DATA_SHADER_MODEL model{D3D_SHADER_MODEL_6_2};
    return device && SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof(model))) &&
           model.HighestShaderModel >= D3D_SHADER_MODEL_6_2;
}

inline bool MakesPictures(const temporal::Device& device) { return RunsShaders(device); }

}  // namespace FSR3_RENDERER::side

#endif

namespace side = FSR3_RENDERER::side;
