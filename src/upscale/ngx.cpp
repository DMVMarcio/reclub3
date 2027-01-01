#include "upscale/ngx.h"

#ifdef MC3_DLSS

#include "common/library.h"
#include "core/log.h"
#include "upscale/dlss.h"

namespace {

// what NVIDIA tells programs without a number of their own apart by: any one, always the same
constexpr char kProject[] = "3b1f5a52-6f0e-4c0e-9d0c-4d43334d4944", kVersion[] = "1.0";

temporal::Device g_device;
std::unique_ptr<ngx::Renderer> g_renderer;
NVSDK_NGX_Parameter* g_parameters = nullptr;

}  // namespace

namespace ngx {

const Project& Ours() {
    static const std::wstring folder = library::Folder().wstring(), data = (library::Folder() / L"logs").wstring();
    static const wchar_t* const folders[] = {folder.c_str()};
    static const NVSDK_NGX_FeatureCommonInfo info = [] {
        NVSDK_NGX_FeatureCommonInfo i{};
        i.PathListInfo = {.Path = const_cast<wchar_t const**>(folders), .Length = 1};
        // no files of its own: that takes somewhere else for its messages to go
        i.LoggingInfo = {.LoggingCallback = [](const char*, NVSDK_NGX_Logging_Level, NVSDK_NGX_Feature) {},
                         .MinimumLoggingLevel = NVSDK_NGX_LOGGING_LEVEL_OFF,
                         .DisableOtherLoggingSinks = true};
        return i;
    }();
    static const Project project{kProject, kVersion, data.c_str(), &info};
    return project;
}

Started Start(const temporal::Device& device) {
    if (device && g_device == device) return {g_parameters ? g_renderer.get() : nullptr, g_parameters};
    dlss::Stop();  // with what was made for the other
    std::error_code ec;
    if (!device || !std::filesystem::exists(library::Folder() / dlss::kLibrary, ec)) return {};
    g_renderer = device.api == temporal::Device::Api::kVulkan ? Vulkan() : Direct3D();
    if (!g_renderer) return {};
    g_device = device;  // asked once of each
    const NVSDK_NGX_Result made = g_renderer->Start(device, Ours());
    if (NVSDK_NGX_FAILED(made)) {
        LOGR("DLSS: not for this graphics card (%08X)", unsigned(made));
        g_renderer = nullptr;
        return {};
    }
    if (NVSDK_NGX_FAILED(g_renderer->Parameters(&g_parameters))) g_parameters = nullptr;
    return {g_parameters ? g_renderer.get() : nullptr, g_parameters};
}

void Stop() {
    if (g_renderer) g_renderer->Stop(g_parameters);
    g_renderer = nullptr;
    g_parameters = nullptr;
    g_device = {};
}

}  // namespace ngx

#endif
