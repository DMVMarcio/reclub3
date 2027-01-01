// FSR 3's frame generation by AMD's source, in the library built for each renderer
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "upscale/fsr3_sides.h"
#include "renderer.h"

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
    auto backend = side::Backend(f.device);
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

}  // namespace

namespace FSR3_RENDERER::frames {

bool Available(const temporal::Device& device) { return side::MakesPictures(device); }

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
    d.depth = side::Resource(f.depth);
    d.motionVectors = side::Resource(f.motion);
    return Good(ffxDispatch(&g_context, &d.header), "reading the scene");
}

bool Make(const temporal::Frame& f, const fsr3_frames::Pictures& p) {
    // the renderer shows the pictures itself, no swap chain is to be told of them
    ffxConfigureDescFrameGeneration c{};
    c.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
    c.frameGenerationEnabled = true;
    c.HUDLessColor = side::Resource(p.scene);
    c.flags = FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY;
    c.frameID = g_frame;
    if (!Good(ffxConfigure(&g_context, &c.header), "setting it up")) return false;
    ffxDispatchDescFrameGeneration d{};
    d.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION;
    d.commandList = f.list;
    d.presentColor = side::Resource(p.shown);
    d.numGeneratedFrames = std::min(p.count, uint32_t(p.between.size()));
    for (uint32_t i = 0; i < d.numGeneratedFrames; i++)
        if (p.between[i]) d.outputs[i] = side::Resource(p.between[i]);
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

}  // namespace FSR3_RENDERER::frames
