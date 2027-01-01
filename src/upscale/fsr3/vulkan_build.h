#pragma once
// Before each of AMD's files as they are built for Vulkan: its few direct calls go to the functions the renderer has
// loaded, and where there is a library for Direct3D 12 as well, what both would call alike gets names of its own.
#include "gpu/vulkan_api.h"

#ifndef _WIN32
// Microsoft's own of C's functions for text, as far as AMD uses them: what does not fit is cut
#include <cstdio>
#include <cstdlib>
#include <cwchar>

inline constexpr size_t _TRUNCATE = size_t(-1);

inline void wcscpy_s(wchar_t* to, size_t size, const wchar_t* from) {
    size_t i = 0;
    for (; i + 1 < size && from[i]; i++) to[i] = from[i];
    if (size) to[i] = 0;
}
template <size_t N>
void wcscpy_s(wchar_t (&to)[N], const wchar_t* from) {
    wcscpy_s(to, N, from);
}
inline void strncpy_s(char* to, size_t size, const char* from, size_t) { std::snprintf(to, size, "%s", from); }
template <class... A>
int sprintf_s(char* to, size_t size, const char* format, A... a) {
    return std::snprintf(to, size, format, a...);
}
inline void wcstombs_s(size_t* done, char* to, size_t size, const wchar_t* from, size_t) {
    *done = std::wcstombs(to, from, size);
    if (*done >= size) to[size - 1] = 0;
}
#endif

using gpu::vkAllocateMemory;
using gpu::vkCreateBuffer;
using gpu::vkCreateImage;
using gpu::vkDestroyBuffer;
using gpu::vkDestroyImage;
using gpu::vkEnumerateDeviceExtensionProperties;
using gpu::vkGetBufferMemoryRequirements;
using gpu::vkGetDeviceProcAddr;
using gpu::vkGetImageMemoryRequirements;
using gpu::vkGetPhysicalDeviceFeatures2;
using gpu::vkGetPhysicalDeviceMemoryProperties;
using gpu::vkGetPhysicalDeviceProperties;
using gpu::vkGetPhysicalDeviceProperties2;

#define fsr3_shaders fsr3_shaders_Vulkan
#define CreateBackend CreateBackend_Vulkan
#define ffxAssertReport ffxAssertReport_Vulkan
#define ffxAssertSetPrintingCallback ffxAssertSetPrintingCallback_Vulkan
#define ffxConfigure ffxConfigure_Vulkan
#define ffxCreateContext ffxCreateContext_Vulkan
#define ffxDestroyContext ffxDestroyContext_Vulkan
#define ffxDispatch ffxDispatch_Vulkan
#define ffxFrameInterpolationContextCreate ffxFrameInterpolationContextCreate_Vulkan
#define ffxFrameInterpolationContextDestroy ffxFrameInterpolationContextDestroy_Vulkan
#define ffxFrameInterpolationContextEnqueueRefreshPipelineRequest \
    ffxFrameInterpolationContextEnqueueRefreshPipelineRequest_Vulkan
#define ffxFrameInterpolationContextGetGpuMemoryUsage ffxFrameInterpolationContextGetGpuMemoryUsage_Vulkan
#define ffxFrameInterpolationDispatch ffxFrameInterpolationDispatch_Vulkan
#define ffxFrameInterpolationGetGpuMemoryUsage ffxFrameInterpolationGetGpuMemoryUsage_Vulkan
#define ffxFrameInterpolationGetSharedResourceDescriptions ffxFrameInterpolationGetSharedResourceDescriptions_Vulkan
#define ffxFrameInterpolationPrepare ffxFrameInterpolationPrepare_Vulkan
#define ffxFrameInterpolationResourceIsNull ffxFrameInterpolationResourceIsNull_Vulkan
#define ffxFrameInterpolationSetGlobalDebugMessage ffxFrameInterpolationSetGlobalDebugMessage_Vulkan
#define ffxOpticalflowContextCreate ffxOpticalflowContextCreate_Vulkan
#define ffxOpticalflowContextDestroy ffxOpticalflowContextDestroy_Vulkan
#define ffxOpticalflowContextDispatch ffxOpticalflowContextDispatch_Vulkan
#define ffxOpticalflowContextGetGpuMemoryUsage ffxOpticalflowContextGetGpuMemoryUsage_Vulkan
#define ffxOpticalflowGetGpuMemoryUsage ffxOpticalflowGetGpuMemoryUsage_Vulkan
#define ffxOpticalflowGetSharedResourceDescriptions ffxOpticalflowGetSharedResourceDescriptions_Vulkan
#define ffxOpticalflowResourceIsNull ffxOpticalflowResourceIsNull_Vulkan
#define ffxPrintMessage ffxPrintMessage_Vulkan
#define ffxProvider ffxProvider_Vulkan
#define ffxProvider_Fsr3FrameGeneration ffxProvider_Fsr3FrameGeneration_Vulkan
#define ffxProviderExternal ffxProviderExternal_Vulkan
#define ffxQuery ffxQuery_Vulkan
#define ffxQueryFallback ffxQueryFallback_Vulkan
#define ffxSafeReleaseCopyResource ffxSafeReleaseCopyResource_Vulkan
#define ffxSafeReleasePipeline ffxSafeReleasePipeline_Vulkan
#define ffxSafeReleaseResource ffxSafeReleaseResource_Vulkan
#define ffxSetPrintMessageCallback ffxSetPrintMessageCallback_Vulkan
#define ffxSharedContextGetGpuMemoryUsage ffxSharedContextGetGpuMemoryUsage_Vulkan
#define frameInterpolationGetPermutationBlobByIndex frameInterpolationGetPermutationBlobByIndex_Vulkan
#define frameInterpolationIsWave64 frameInterpolationIsWave64_Vulkan
#define GetBackendContextGpuMemoryUsage GetBackendContextGpuMemoryUsage_Vulkan
#define GetDevice GetDevice_Vulkan
#define GetResourceSizeFromDescription GetResourceSizeFromDescription_Vulkan
#define opticalflowGetPermutationBlobByIndex opticalflowGetPermutationBlobByIndex_Vulkan
#define opticalflowIsWave64 opticalflowIsWave64_Vulkan
