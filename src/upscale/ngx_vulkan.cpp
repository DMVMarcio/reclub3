// before NVIDIA's headers, which include Vulkan's with its functions
#include "gpu/vulkan_api.h"
#include "upscale/ngx.h"

#ifdef MC3_DLSS

#include <nvsdk_ngx_helpers_vk.h>

#include <algorithm>

#include "upscale/dlss.h"
#include "upscale/dlss_pictures.h"

namespace {

VkCommandBuffer List(void* list) { return static_cast<VkCommandBuffer>(list); }

NVSDK_NGX_Resource_VK Resource(const temporal::Picture& p) {
    return NVSDK_NGX_Create_ImageView_Resource_VK(static_cast<VkImageView>(p.view), static_cast<VkImage>(p.image),
                                                  {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}, VkFormat(p.format), p.size.w,
                                                  p.size.h, p.written);
}

class VulkanNgx final : public ngx::Renderer {
public:
    NVSDK_NGX_Result Start(const temporal::Device& d, const ngx::Project& p) override {
        device_ = static_cast<VkDevice>(d.device);
        return NVSDK_NGX_VULKAN_Init_with_ProjectID(p.id, NVSDK_NGX_ENGINE_TYPE_CUSTOM, p.version, p.data,
                                                    static_cast<VkInstance>(d.instance),
                                                    static_cast<VkPhysicalDevice>(d.physical), device_,
                                                    gpu::vkGetInstanceProcAddr, gpu::vkGetDeviceProcAddr, p.info);
    }
    NVSDK_NGX_Result Parameters(NVSDK_NGX_Parameter** out) override {
        return NVSDK_NGX_VULKAN_GetCapabilityParameters(out);
    }
    void Stop(NVSDK_NGX_Parameter* parameters) override {
        if (parameters) NVSDK_NGX_VULKAN_DestroyParameters(parameters);
        NVSDK_NGX_VULKAN_Shutdown1(device_);
    }
    NVSDK_NGX_Result Create(void* list, NVSDK_NGX_Parameter* parameters, NVSDK_NGX_DLSS_Create_Params& how,
                            NVSDK_NGX_Handle** out) override {
        return NGX_VULKAN_CREATE_DLSS_EXT1(device_, List(list), 1, 1, out, parameters, &how);
    }
    NVSDK_NGX_Result Upscale(const temporal::Frame& f, NVSDK_NGX_Parameter* parameters,
                             NVSDK_NGX_Handle* feature) override {
        NVSDK_NGX_Resource_VK colour = Resource(f.colour), output = Resource(f.output), depth = Resource(f.depth),
                              motion = Resource(f.motion), passing = Resource(f.passing);
        NVSDK_NGX_VK_DLSS_Eval_Params p{};
        p.Feature.pInColor = &colour;
        p.Feature.pInOutput = &output;
        p.pInDepth = &depth;
        p.pInMotionVectors = &motion;
        p.pInBiasCurrentColorMask = &passing;
        p.InJitterOffsetX = f.jitter[0];
        p.InJitterOffsetY = f.jitter[1];
        p.InRenderSubrectDimensions = {f.from.w, f.from.h};
        p.InReset = f.reset;
        p.InMVScaleX = p.InMVScaleY = 1;
        p.InFrameTimeDeltaInMsec = f.milliseconds;
        return NGX_VULKAN_EVALUATE_DLSS_EXT(List(f.list), feature, parameters, &p);
    }
    void Release(NVSDK_NGX_Handle* feature) override { NVSDK_NGX_VULKAN_ReleaseFeature(feature); }

private:
    VkDevice device_ = VK_NULL_HANDLE;
};

}  // namespace

std::unique_ptr<ngx::Renderer> ngx::Vulkan() { return std::make_unique<VulkanNgx>(); }
#ifndef _WIN32
std::unique_ptr<ngx::Renderer> ngx::Direct3D() { return nullptr; }
#endif

std::vector<std::string> dlss::Extensions(void* instance, void* physical) {
    std::vector<std::string> names;
    const ngx::Project& ours = ngx::Ours();
    NVSDK_NGX_FeatureDiscoveryInfo about{};
    about.SDKVersion = NVSDK_NGX_Version_API;
    about.Identifier.IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id;
    about.Identifier.v.ProjectDesc = {ours.id, NVSDK_NGX_ENGINE_TYPE_CUSTOM, ours.version};
    about.ApplicationDataPath = ours.data;
    about.FeatureInfo = ours.info;
    uint32_t count = 0;
    VkExtensionProperties* found = nullptr;
    for (const NVSDK_NGX_Feature feature : {NVSDK_NGX_Feature_SuperSampling, NVSDK_NGX_Feature_FrameGeneration}) {
        if (feature == NVSDK_NGX_Feature_FrameGeneration && !dlss_pictures::Installed()) continue;
        about.FeatureID = feature;
        const NVSDK_NGX_Result got =
            instance ? NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements(static_cast<VkInstance>(instance),
                                                                              static_cast<VkPhysicalDevice>(physical),
                                                                              &about, &count, &found)
                     : NVSDK_NGX_VULKAN_GetFeatureInstanceExtensionRequirements(&about, &count, &found);
        if (NVSDK_NGX_FAILED(got)) continue;
        for (uint32_t i = 0; i < count; i++)
            if (std::ranges::find(names, found[i].extensionName) == names.end())
                names.emplace_back(found[i].extensionName);
    }
    return names;
}

#endif
