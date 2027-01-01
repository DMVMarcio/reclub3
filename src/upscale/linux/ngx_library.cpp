// before NVIDIA's headers, which include Vulkan's with its functions
#include "gpu/vulkan_api.h"
#include "upscale/ngx.h"

#ifdef MC3_DLSS

#include <dlfcn.h>
#include <nvsdk_ngx_vk.h>

#include "common/library.h"
#include "core/log.h"

// What NVIDIA gives programs to call DLSS with wants GNU's C++ library, which this one does not use: it stands in a
// small library of its own (cmake/Upscalers.cmake), and these pass on to it under the same names.
namespace {

void* Library() {
    static void* const library = [] {
        void* l = dlopen((library::Folder() / "lib/libReClub3-ngx.so").c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!l) LOGR("DLSS: %s", dlerror());
        return l;
    }();
    return library;
}

template <class F>
F* Find(const char* name) {
    return Library() ? reinterpret_cast<F*>(dlsym(Library(), name)) : nullptr;
}

}  // namespace

#define PASS(name, given, passed)                                         \
    NVSDK_NGX_Result NVSDK_CONV name given {                              \
        static const auto real = Find<decltype(name)>(#name);             \
        return real ? real passed : NVSDK_NGX_Result_FAIL_NotImplemented; \
    }
#define SET(name, type)                                                           \
    void NVSDK_CONV name(NVSDK_NGX_Parameter* to, const char* what, type value) { \
        static const auto real = Find<decltype(name)>(#name);                     \
        if (real) real(to, what, value);                                          \
    }

extern "C" {
PASS(NVSDK_NGX_VULKAN_Init_with_ProjectID,
     (const char* id, NVSDK_NGX_EngineType engine, const char* version, const wchar_t* data, VkInstance instance,
      VkPhysicalDevice physical, VkDevice device, PFN_vkGetInstanceProcAddr of_instance,
      PFN_vkGetDeviceProcAddr of_device, const NVSDK_NGX_FeatureCommonInfo* info, NVSDK_NGX_Version sdk),
     (id, engine, version, data, instance, physical, device, of_instance, of_device, info, sdk))
PASS(NVSDK_NGX_VULKAN_Shutdown1, (VkDevice device), (device))
PASS(NVSDK_NGX_VULKAN_GetCapabilityParameters, (NVSDK_NGX_Parameter * *out), (out))
PASS(NVSDK_NGX_VULKAN_DestroyParameters, (NVSDK_NGX_Parameter * p), (p))
PASS(NVSDK_NGX_VULKAN_CreateFeature,
     (VkCommandBuffer list, NVSDK_NGX_Feature feature, NVSDK_NGX_Parameter* p, NVSDK_NGX_Handle** out),
     (list, feature, p, out))
PASS(NVSDK_NGX_VULKAN_CreateFeature1,
     (VkDevice device, VkCommandBuffer list, NVSDK_NGX_Feature feature, NVSDK_NGX_Parameter* p, NVSDK_NGX_Handle** out),
     (device, list, feature, p, out))
PASS(NVSDK_NGX_VULKAN_EvaluateFeature_C,
     (VkCommandBuffer list, const NVSDK_NGX_Handle* feature, const NVSDK_NGX_Parameter* p,
      PFN_NVSDK_NGX_ProgressCallback_C progress),
     (list, feature, p, progress))
PASS(NVSDK_NGX_VULKAN_ReleaseFeature, (NVSDK_NGX_Handle * feature), (feature))
PASS(NVSDK_NGX_VULKAN_GetFeatureInstanceExtensionRequirements,
     (const NVSDK_NGX_FeatureDiscoveryInfo* about, uint32_t* count, VkExtensionProperties** out), (about, count, out))
PASS(NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements,
     (VkInstance instance, VkPhysicalDevice physical, const NVSDK_NGX_FeatureDiscoveryInfo* about, uint32_t* count,
      VkExtensionProperties** out),
     (instance, physical, about, count, out))
SET(NVSDK_NGX_Parameter_SetI, int)
SET(NVSDK_NGX_Parameter_SetUI, unsigned int)
SET(NVSDK_NGX_Parameter_SetF, float)
SET(NVSDK_NGX_Parameter_SetVoidPointer, void*)
}

#endif
