// before NVIDIA's headers, which include Vulkan's with its functions
#include "gpu/vulkan_api.h"
#include "upscale/dlss_pictures.h"
#include "upscale/ngx.h"

#ifdef MC3_DLSS

#include <nvsdk_ngx_helpers_dlssg_vk.h>
#include <nvsdk_ngx_helpers_vk.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <limits>
#include <utility>

#include "common/library.h"
#include "core/log.h"

namespace {

ngx::Started g_ngx;
NVSDK_NGX_Handle* g_feature = nullptr;
temporal::Size g_to{};  // it was made for
uint32_t g_most = 0;

NVSDK_NGX_Resource_VK Resource(const temporal::Picture& p) {
    return NVSDK_NGX_Create_ImageView_Resource_VK(static_cast<VkImageView>(p.view), static_cast<VkImage>(p.image),
                                                  {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}, VkFormat(p.format), p.size.w,
                                                  p.size.h, p.written);
}

bool Ensure(const temporal::Frame& f, const temporal::Picture& shown) {
    if (g_feature) return g_to == f.to;
    NVSDK_NGX_DLSSG_Create_Params p{};
    p.Width = f.to.w;
    p.Height = f.to.h;
    p.NativeBackbufferFormat = shown.format;
    p.RenderWidth = f.from.w;
    p.RenderHeight = f.from.h;
    const NVSDK_NGX_Result made =
        NGX_VK_CREATE_DLSSG(static_cast<VkCommandBuffer>(f.list), 1, 1, &g_feature, g_ngx.parameters, &p);
    if (NVSDK_NGX_FAILED(made)) {
        g_feature = nullptr;
        LOGE("DLSS frame generation: none for %ux%u (%08X)", f.to.w, f.to.h, unsigned(made));
        g_ngx = {};  // asked once
        return false;
    }
    g_to = f.to;
    LOGR("DLSS frame generation: %ux%u, movement of %ux%u", f.to.w, f.to.h, f.from.w, f.from.h);
    return true;
}

NVSDK_NGX_DLSSG_Opt_Eval_Params About(const temporal::Frame& f, const dlss_frames::Camera& c, uint32_t pictures) {
    NVSDK_NGX_DLSSG_Opt_Eval_Params o{};
    o.multiFrameCount = pictures;
    std::memcpy(o.cameraViewToClip, c.to_clip, sizeof(c.to_clip));
    std::memcpy(o.clipToCameraView, c.from_clip, sizeof(c.from_clip));
    std::memcpy(o.clipToPrevClip, c.to_last_clip, sizeof(c.to_last_clip));
    std::memcpy(o.prevClipToClip, c.from_last_clip, sizeof(c.from_last_clip));
    for (int i = 0; i < 4; i++) o.clipToLensClip[i][i] = 1;
    for (int i = 0; i < 2; i++) o.jitterOffset[i] = f.jitter[i];
    o.mvecScale[0] = 1 / float(f.from.w);
    o.mvecScale[1] = 1 / float(f.from.h);
    std::memcpy(o.cameraUp, c.up, sizeof(c.up));
    std::memcpy(o.cameraRight, c.right, sizeof(c.right));
    std::memcpy(o.cameraFwd, c.forward, sizeof(c.forward));
    o.cameraNear = f.nearest;
    o.cameraFar = f.farthest;
    o.cameraFOV = f.fov;
    o.cameraAspectRatio = c.aspect;
    o.depthInverted = true;
    o.cameraMotionIncluded = true;
    o.reset = f.reset;
    o.motionVectorsInvalidValue = std::numeric_limits<float>::max();  // there are none
    o.mvecsSubrectSize = o.depthSubrectSize = {f.from.w, f.from.h};
    o.hudLessSubrectSize = o.uiAlphaSubrectSize = o.backbufferSubrectSize =
        o.outputInterpSubrectSize = {f.to.w, f.to.h};
    return o;
}

}  // namespace

namespace dlss_pictures {

bool Installed() {
    static std::atomic<bool> there{false};  // once it is, it stays
    std::error_code ec;
    if (!there) there = std::filesystem::exists(library::Folder() / kLibrary, ec);
    return there;
}

bool Available(const temporal::Device& device) {
    g_ngx = {};
    if (device.api != temporal::Device::Api::kVulkan || !Installed()) return false;
    g_ngx = ngx::Start(device);
    if (!g_ngx.renderer) return false;
    int available = 0;
    g_ngx.parameters->Get(NVSDK_NGX_Parameter_FrameGeneration_Available, &available);
    if (!available) g_ngx.parameters->Get(NVSDK_NGX_Parameter_FrameInterpolation_Available, &available);
    unsigned most = 0;
    g_ngx.parameters->Get(NVSDK_NGX_DLSSG_Parameter_MultiFrameCountMax, &most);
    g_most = std::clamp(most, 1u, 5u);
    if (!available) {
        int why = 0;
        g_ngx.parameters->Get(NVSDK_NGX_Parameter_FrameGeneration_FeatureInitResult, &why);
        static bool told = false;
        if (!std::exchange(told, true)) LOGR("DLSS frame generation: not on this computer (%08X)", unsigned(why));
        g_ngx = {};
    }
    return available;
}

uint32_t Most() { return g_most; }

bool Make(const temporal::Frame& f, const dlss_frames::Camera& camera, const Pictures& p) {
    if (!g_ngx.renderer || !Ensure(f, p.shown)) return false;
    NVSDK_NGX_Resource_VK shown = Resource(p.shown), scene = Resource(p.scene), display = Resource(p.display),
                          depth = Resource(f.depth), motion = Resource(f.motion);
    NVSDK_NGX_DLSSG_Opt_Eval_Params about = About(f, camera, p.count);
    for (uint32_t i = 0; i < p.count; i++) {
        NVSDK_NGX_Resource_VK made = Resource(p.between[i]);
        NVSDK_NGX_VK_DLSSG_Eval_Params e{};
        e.pBackbuffer = &shown;
        e.pDepth = &depth;
        e.pMVecs = &motion;
        e.pHudless = &scene;
        e.pUIAlpha = &display;
        e.pOutputInterpFrame = &made;
        about.multiFrameIndex = i + 1;
        const NVSDK_NGX_Result done =
            NGX_VK_EVALUATE_DLSSG(static_cast<VkCommandBuffer>(f.list), g_feature, g_ngx.parameters, &e, &about);
        if (NVSDK_NGX_SUCCEED(done)) continue;
        static bool told = false;
        if (!std::exchange(told, true)) LOGE("DLSS frame generation: failed (%08X)", unsigned(done));
        return false;
    }
    return true;
}

void Reset() {
    if (g_feature) NVSDK_NGX_VULKAN_ReleaseFeature(g_feature);
    g_feature = nullptr;
}

}  // namespace dlss_pictures

#else

namespace dlss_pictures {
bool Installed() { return false; }
bool Available(const temporal::Device&) { return false; }
uint32_t Most() { return 0; }
bool Make(const temporal::Frame&, const dlss_frames::Camera&, const Pictures&) { return false; }
void Reset() {}
}  // namespace dlss_pictures

#endif
