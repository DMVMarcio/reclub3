#include "upscale/fsr3.h"

#ifdef MC3_FSR3

#include "common/library.h"
// the library's own headers want the two above
#include <d3d12.h>
#include <ffx_api/dx12/ffx_api_dx12.h>
#include <ffx_api/ffx_api_loader.h>
#include <ffx_api/ffx_upscale.h>

#include <utility>

#include "core/log.h"

namespace {

constexpr wchar_t kLibrary[] = L"amd_fidelityfx_dx12.dll";
constexpr float kSharpness = 0.3f;

ffxFunctions g_ffx{};
ffxContext g_context = nullptr;
temporal::Size g_size{};  // it was made for

bool Load() {
    static const bool loaded = [] {
        HMODULE module = library::Load(kLibrary);
        if (module) ffxLoadFunctions(&g_ffx, module);
        return module && g_ffx.CreateContext && g_ffx.DestroyContext && g_ffx.Query && g_ffx.Dispatch;
    }();
    return loaded;
}

bool Ensure(const temporal::Frame& f) {
    if (g_context) return g_size == f.to;
    ffxCreateBackendDX12Desc backend{};
    backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
    backend.device = f.device;
    ffxCreateContextDescUpscale d{};
    d.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
    d.header.pNext = &backend.header;
    d.flags =
        FFX_UPSCALE_ENABLE_AUTO_EXPOSURE | FFX_UPSCALE_ENABLE_DEPTH_INVERTED | FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE;
    d.maxRenderSize = d.maxUpscaleSize = {f.to.w, f.to.h};
    ffxReturnCode_t made = g_ffx.CreateContext(&g_context, &d.header, nullptr);
    if (made != FFX_API_RETURN_OK) {
        g_context = nullptr;
        LOGE("FSR 3: no upscaler for %ux%u (%u)", f.to.w, f.to.h, made);
        return false;
    }
    g_size = f.to;
    LOGR("FSR 3: %ux%u to %ux%u", f.from.w, f.from.h, f.to.w, f.to.h);
    return true;
}

}  // namespace

namespace fsr3 {

bool Available(ID3D12Device* device) {
    if (!device || !Load()) return false;
    uint64_t versions = 0;
    ffxQueryDescGetVersions q{};
    q.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
    q.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
    q.device = device;
    q.outputCount = &versions;
    return g_ffx.Query(nullptr, &q.header) == FFX_API_RETURN_OK && versions;
}

bool Upscale(const temporal::Frame& f) {
    if (!Load() || !Ensure(f)) return false;
    ffxDispatchDescUpscale d{};
    d.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
    d.commandList = f.list;
    d.color = ffxApiGetResourceDX12(f.colour, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    d.depth = ffxApiGetResourceDX12(f.depth, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    d.motionVectors = ffxApiGetResourceDX12(f.motion, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    d.reactive = ffxApiGetResourceDX12(f.passing, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    d.output = ffxApiGetResourceDX12(f.output, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
    d.jitterOffset = {f.jitter[0], f.jitter[1]};
    d.motionVectorScale = {1, 1};
    d.renderSize = {f.from.w, f.from.h};
    d.upscaleSize = {f.to.w, f.to.h};
    d.enableSharpening = true;
    d.sharpness = kSharpness;
    d.frameTimeDelta = f.milliseconds;
    d.preExposure = 1;
    d.reset = f.reset;
    d.cameraNear = f.nearest;
    d.cameraFar = f.farthest;
    d.cameraFovAngleVertical = f.fov;
    d.viewSpaceToMetersFactor = 1;
    d.flags = FFX_UPSCALE_FLAG_NON_LINEAR_COLOR_SRGB;
    ffxReturnCode_t done = g_ffx.Dispatch(&g_context, &d.header);
    static bool told = false;
    if (done != FFX_API_RETURN_OK && !std::exchange(told, true)) LOGE("FSR 3: failed (%u)", done);
    return done == FFX_API_RETURN_OK;
}

void Reset() {
    if (g_context) g_ffx.DestroyContext(&g_context, nullptr);
    g_context = nullptr;
}

}  // namespace fsr3

#else

namespace fsr3 {
bool Available(ID3D12Device*) { return false; }
bool Upscale(const temporal::Frame&) { return false; }
void Reset() {}
}  // namespace fsr3

#endif
