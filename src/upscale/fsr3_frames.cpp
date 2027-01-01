#include "upscale/fsr3_frames.h"

#ifdef MC3_FSR3

// not the headers of the signed library, which are of another version: this unit is the only one of src/ to see these
#define NOMINMAX
#include <d3d12.h>

#include <api/include/dx12/ffx_api_dx12.h>
#include <framegeneration/include/ffx_framegeneration.h>

#include <algorithm>
#include <utility>

#include "core/log.h"

namespace {

ffxContext g_context = nullptr;
temporal::Size g_from{}, g_to{};  // it was made for
uint64_t g_frame = 0;             // the library starts over when one is left out

bool Ensure(const temporal::Frame& f) {
    if (g_context) return g_from == f.from && g_to == f.to;
    ffxCreateBackendDX12Desc backend{};
    backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
    backend.device = f.device;
    ffxCreateContextDescFrameGeneration d{};
    d.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;
    d.header.pNext = &backend.header;
    d.flags = FFX_FRAMEGENERATION_ENABLE_DEPTH_INVERTED;
    d.displaySize = {f.to.w, f.to.h};
    d.maxRenderSize = {f.from.w, f.from.h};
    d.backBufferFormat = FFX_API_SURFACE_FORMAT_R8G8B8A8_UNORM;
    const ffxReturnCode_t made = ffxCreateContext(&g_context, &d.header, nullptr);
    static bool told = false;
    if (made != FFX_API_RETURN_OK) {
        g_context = nullptr;
        if (!std::exchange(told, true)) LOGE("FSR 3: no frame generation for %ux%u (%u)", f.to.w, f.to.h, made);
        return false;
    }
    g_from = f.from, g_to = f.to;
    LOGR("FSR 3 frame generation: %ux%u, movement of %ux%u", f.to.w, f.to.h, f.from.w, f.from.h);
    return true;
}

bool Good(ffxReturnCode_t done, const char* what) {
    static bool told = false;
    if (done != FFX_API_RETURN_OK && !std::exchange(told, true))
        LOGE("FSR 3 frame generation: %s failed (%u)", what, done);
    return done == FFX_API_RETURN_OK;
}

FfxApiResource Read(ID3D12Resource* r) { return ffxApiGetResourceDX12(r, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ); }

}  // namespace

namespace fsr3_frames {

bool Available(ID3D12Device* device) {
    D3D12_FEATURE_DATA_SHADER_MODEL model{D3D_SHADER_MODEL_6_2};
    return device && SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof(model))) &&
           model.HighestShaderModel >= D3D_SHADER_MODEL_6_2;
}

bool Prepare(const temporal::Frame& f) {
    if (!Ensure(f)) return false;
    ffxDispatchDescFrameGenerationPrepare d{};
    d.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE;
    d.frameID = ++g_frame;
    d.commandList = f.list;
    d.renderSize = {f.from.w, f.from.h};
    d.jitterOffset = {f.jitter[0], f.jitter[1]};
    d.motionVectorScale = {1, 1};
    d.frameTimeDelta = f.milliseconds;
    d.cameraNear = f.nearest;
    d.cameraFar = f.farthest;
    d.cameraFovAngleVertical = f.fov;
    d.viewSpaceToMetersFactor = 1;
    d.depth = Read(f.depth);
    d.motionVectors = Read(f.motion);
    return Good(ffxDispatch(&g_context, &d.header), "reading the scene");
}

bool Make(const temporal::Frame& f, const Pictures& p) {
    // the renderer shows the pictures itself, no swap chain is to be told of them
    ffxConfigureDescFrameGeneration c{};
    c.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
    c.frameGenerationEnabled = true;
    c.HUDLessColor = Read(p.scene);
    c.flags = FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY;
    c.frameID = g_frame;
    if (!Good(ffxConfigure(&g_context, &c.header), "setting it up")) return false;
    ffxDispatchDescFrameGeneration d{};
    d.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION;
    d.commandList = f.list;
    d.presentColor = Read(p.shown);
    d.numGeneratedFrames = std::min(p.count, uint32_t(p.between.size()));
    for (uint32_t i = 0; i < d.numGeneratedFrames; i++)
        if (p.between[i]) d.outputs[i] = ffxApiGetResourceDX12(p.between[i], FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
    d.reset = f.reset;
    d.backbufferTransferFunction = FFX_API_BACKBUFFER_TRANSFER_FUNCTION_SRGB;
    d.minMaxLuminance[1] = 200;  // nits, of use to HDR alone
    d.generationRect = {0, 0, int32_t(f.to.w), int32_t(f.to.h)};
    d.frameID = g_frame;
    return Good(ffxDispatch(&g_context, &d.header), "making pictures");
}

void Reset() {
    if (g_context) ffxDestroyContext(&g_context, nullptr);
    g_context = nullptr;
}

}  // namespace fsr3_frames

#else

namespace fsr3_frames {
bool Available(ID3D12Device*) { return false; }
bool Prepare(const temporal::Frame&) { return false; }
bool Make(const temporal::Frame&, const Pictures&) { return false; }
void Reset() {}
}  // namespace fsr3_frames

#endif
