#include "launcher/hardware.h"

#include <atomic>
#include <cstdlib>
#include <thread>

#include "app/app.h"
#include "app/panel.h"
#include "common/ray_tracing.h"
#include "common/frame_generation.h"
#include "common/upscaling.h"
#include "core/log.h"
#include "gpu/backend.h"
#include "launcher/download.h"
#include "upscale/dlss_frames.h"
#include "upscale/dlss_pictures.h"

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

int PicturesMade(const std::string& name) {
    const size_t at = name.find("RTX ");
    if (at == std::string::npos) return 0;
    const int number = std::atoi(name.c_str() + at + 4);
    if (number >= 5000 && number < 10000 && name.find("GeForce") != std::string::npos) return 5;
    if (number >= 4000 && number < 5000 && name.find("GeForce") != std::string::npos) return 1;
    if (name.find("RTX PRO") != std::string::npos) return 5;
    return name.find("Ada") != std::string::npos ? 1 : 0;
}

bool Known() { return g_known; }

const Card& Get() {
    static const Card none;
    return g_known ? g_card : none;
}

void Offer() {
    const Card& card = Get();
    const app::Renderer renderer = gpu::Renderer(app::Get().renderer);
    const bool d3d12 = renderer == app::Renderer::D3D12, vulkan = renderer == app::Renderer::Vulkan;
    upscaling::g_available[upscaling::kFsr3] = d3d12 ? card.fsr3 : vulkan && card.fsr3_vulkan;
    frame_generation::g_available = d3d12 ? card.fsr3_frames : vulkan && card.fsr3_vulkan;
    frame_generation::g_dlss = card.frames && (d3d12 ? dlss_frames::Installed() : vulkan && dlss_pictures::Installed());
    if (card.frames) frame_generation::g_most = uint32_t(card.frames);
    upscaling::g_available[upscaling::kDlss] = (d3d12 || vulkan) && card.dlss && download::Installed();
    ray_tracing::g_available = (d3d12 || vulkan) && card.rays;
}

void TakeBack() {
    upscaling::g_available[upscaling::kFsr3] = false;
    frame_generation::g_available = frame_generation::g_dlss = false;
    upscaling::g_available[upscaling::kDlss] = false;
    ray_tracing::g_available = false;
}

}  // namespace launcher::hardware
