// What AMD's interface finds its effects by: here the frame generation of FSR 3 alone.
#include <optional>
#include <span>

#include "api/internal/ffx_provider.h"
#include "backend/dx12/ffx_dx12.h"
#include "framegeneration/fsr3/include/ffx_provider_fsr3framegeneration.h"

namespace {

std::span<ffxProvider* const> Providers() {
    static ffxProvider* const list[] = {&ffxProvider_Fsr3FrameGeneration::GetInstance()};
    return list;
}

}  // namespace

// The backend asks these of AMD's own swap chain, which is left out: gpu::FramePacer shows the pictures
FfxErrorCode ffxSetFrameGenerationConfigToSwapchainDX12(const FfxFrameGenerationConfig*) { return FFX_OK; }
FfxABIVersion ffxGetSwapchainABIDX12(FfxSwapchain) { return FFX_ABI_INVALID; }

ffxProvider* GetProvider(ffxStructType_t descType, uint64_t overrideId, void* device,
                         std::optional<ffxProviderExternal>& extProviderSlot) {
    return GetProvider(descType, overrideId, device, extProviderSlot, Providers());
}

uint64_t GetProviderVersions(ffxStructType_t descType, void* device, uint64_t capacity, uint64_t* versionIds,
                             const char** versionNames, std::optional<ffxProviderExternal>& extProviderSlot) {
    return GetProviderVersions(descType, device, capacity, versionIds, versionNames, extProviderSlot, Providers());
}
