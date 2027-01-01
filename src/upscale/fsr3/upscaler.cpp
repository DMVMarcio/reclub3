// FSR 3's enlarging by AMD's source, for the renderer AMD has no library for
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "upscale/fsr3_sides.h"
#include "renderer.h"

#include <upscalers/include/ffx_upscale.h>

#include <utility>

#include "core/log.h"

namespace {

constexpr float kSharpness = 0.3f;

ffxContext g_context = nullptr;
temporal::Size g_size{};  // it was made for

bool Ensure(const temporal::Frame& f) {
    if (g_context) return g_size == f.to;
    auto backend = side::Backend(f.device);
    ffxCreateContextDescUpscale d{};
    d.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
    d.header.pNext = &backend.header;
    d.flags =
        FFX_UPSCALE_ENABLE_AUTO_EXPOSURE | FFX_UPSCALE_ENABLE_DEPTH_INVERTED | FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE;
    d.maxRenderSize = d.maxUpscaleSize = {f.to.w, f.to.h};
    ffxReturnCode_t made = ffxCreateContext(&g_context, &d.header, nullptr);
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

namespace FSR3_RENDERER::upscaler {

bool Available(const temporal::Device& device) { return side::RunsShaders(device); }

bool Upscale(const temporal::Frame& f) {
    if (!Ensure(f)) return false;
    ffxDispatchDescUpscale d{};
    d.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
    d.commandList = f.list;
    d.color = side::Resource(f.colour);
    d.depth = side::Resource(f.depth);
    d.motionVectors = side::Resource(f.motion);
    d.reactive = side::Resource(f.passing);
    d.output = side::Resource(f.output);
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
    ffxReturnCode_t done = ffxDispatch(&g_context, &d.header);
    static bool told = false;
    if (done != FFX_API_RETURN_OK && !std::exchange(told, true)) LOGE("FSR 3: failed (%u)", done);
    return done == FFX_API_RETURN_OK;
}

void Reset() {
    if (g_context) ffxDestroyContext(&g_context, nullptr);
    g_context = nullptr;
}

}  // namespace FSR3_RENDERER::upscaler
