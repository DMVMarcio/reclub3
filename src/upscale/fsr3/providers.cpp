// What AMD's interface finds its effects by: here the frame generation of FSR 3, and its enlarging where there is no
// library of AMD's for it.
#include <optional>
#include <span>

#include "api/internal/ffx_provider.h"
#ifdef FFX_BACKEND_VK
#include "backend/vk/ffx_vk.h"
#else
#include "backend/dx12/ffx_dx12.h"
#endif
#include "framegeneration/fsr3/include/ffx_provider_fsr3framegeneration.h"
#ifdef FFX_UPSCALER
#include "upscalers/fsr3/include/ffx_provider_fsr3upscale.h"
#endif

namespace {

std::span<ffxProvider* const> Providers() {
    static ffxProvider* const list[] = {
#ifdef FFX_UPSCALER
        &ffxProvider_FSR3Upscale::GetInstance(),
#endif
        &ffxProvider_Fsr3FrameGeneration::GetInstance()};
    return list;
}

}  // namespace

// The backend asks these of AMD's own swap chain, which is left out: gpu::FramePacer shows the pictures
#ifdef FFX_BACKEND_VK
FfxErrorCode ffxSetFrameGenerationConfigToSwapchainVK(const FfxFrameGenerationConfig*) { return FFX_OK; }
#else
FfxErrorCode ffxSetFrameGenerationConfigToSwapchainDX12(const FfxFrameGenerationConfig*) { return FFX_OK; }
FfxABIVersion ffxGetSwapchainABIDX12(FfxSwapchain) { return FFX_ABI_INVALID; }
#endif

ffxProvider* GetProvider(ffxStructType_t descType, uint64_t overrideId, void* device,
                         std::optional<ffxProviderExternal>& extProviderSlot) {
    return GetProvider(descType, overrideId, device, extProviderSlot, Providers());
}

uint64_t GetProviderVersions(ffxStructType_t descType, void* device, uint64_t capacity, uint64_t* versionIds,
                             const char** versionNames, std::optional<ffxProviderExternal>& extProviderSlot) {
    return GetProviderVersions(descType, device, capacity, versionIds, versionNames, extProviderSlot, Providers());
}
