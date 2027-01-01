#include "launcher/hardware.h"

#include <atomic>
#include <thread>

#include "app/app.h"
#include "app/panel.h"
#include "common/ray_tracing.h"
#include "common/frame_generation.h"
#include "common/upscaling.h"
#include "core/log.h"
#include "launcher/download.h"
#include "upscale/dlss_frames.h"

namespace launcher::hardware {

namespace {

Card g_card;
std::atomic<bool> g_known = false;

void Look() {
    g_card = Ask();
    app::panel::SettingsRows();  // it asks for the renderers at its first call, too long for a frame
    LOGR("launcher: %s, %.1f GB, Direct3D 12 %d, rays %d, DLSS %d", g_card.name.c_str(), g_card.memory, g_card.d3d12,
         g_card.rays, g_card.dlss);
    g_known = true;
}

}  // namespace

void Start() {
    if (!g_known) std::thread(Look).detach();
}

bool Known() { return g_known; }

const Card& Get() {
    static const Card none;
    return g_known ? g_card : none;
}

void Offer() {
    const Card& card = Get();
    bool d3d12 = app::Get().renderer == app::Renderer::D3D12;
    upscaling::g_available[upscaling::kFsr3] = d3d12 && card.fsr3;
    frame_generation::g_available = d3d12 && card.fsr3_frames;
    frame_generation::g_dlss = d3d12 && card.frames && dlss_frames::Installed();
    if (card.frames) frame_generation::g_most = uint32_t(card.frames);
    upscaling::g_available[upscaling::kDlss] = d3d12 && card.dlss && download::Installed();
    ray_tracing::g_available = (d3d12 || app::Get().renderer == app::Renderer::Vulkan) && card.rays;
}

void TakeBack() {
    upscaling::g_available[upscaling::kFsr3] = false;
    frame_generation::g_available = frame_generation::g_dlss = false;
    upscaling::g_available[upscaling::kDlss] = false;
    ray_tracing::g_available = false;
}

}  // namespace launcher::hardware
