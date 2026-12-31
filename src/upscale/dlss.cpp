#include "upscale/dlss.h"

#ifdef MC3_DLSS

#include "common/library.h"
// NVIDIA's headers want Direct3D's
#include <d3d12.h>
#include <nvsdk_ngx.h>
#include <nvsdk_ngx_helpers.h>
#include <wrl/client.h>

#include <utility>

#include "common/upscaling.h"
#include "core/log.h"

namespace {

constexpr wchar_t kLibrary[] = L"nvngx_dlss.dll";
// what NVIDIA tells programs without a number of their own apart by: any one, always the same
constexpr char kProject[] = "3b1f5a52-6f0e-4c0e-9d0c-4d43334d4944", kVersion[] = "1.0";
// for upscaling::kFractions
constexpr NVSDK_NGX_PerfQuality_Value kQualities[] = {
    NVSDK_NGX_PerfQuality_Value_DLAA, NVSDK_NGX_PerfQuality_Value_MaxQuality, NVSDK_NGX_PerfQuality_Value_Balanced,
    NVSDK_NGX_PerfQuality_Value_MaxPerf, NVSDK_NGX_PerfQuality_Value_UltraPerformance};

Microsoft::WRL::ComPtr<ID3D12Device> g_device;  // outlives the renderer, which lets go of its own first
NVSDK_NGX_Parameter* g_parameters = nullptr;
NVSDK_NGX_Handle* g_feature = nullptr;
temporal::Size g_from{}, g_to{};  // it was made for

void Stop() {
    if (g_parameters) NVSDK_NGX_D3D12_DestroyParameters(g_parameters);
    if (g_device) NVSDK_NGX_D3D12_Shutdown1(g_device.Get());
    g_parameters = nullptr;
    g_device = nullptr;
}

bool Start(ID3D12Device* device) {
    if (g_device.Get() == device) return g_parameters != nullptr;
    Stop();
    std::filesystem::path folder = library::Folder();
    if (!std::filesystem::exists(folder / kLibrary)) return false;
    const wchar_t* folders[] = {folder.c_str()};
    NVSDK_NGX_FeatureCommonInfo info{};
    info.PathListInfo = {.Path = folders, .Length = 1};
    // no files of its own: that takes somewhere else for its messages to go
    info.LoggingInfo = {.LoggingCallback = [](const char*, NVSDK_NGX_Logging_Level, NVSDK_NGX_Feature) {},
                        .MinimumLoggingLevel = NVSDK_NGX_LOGGING_LEVEL_OFF,
                        .DisableOtherLoggingSinks = true};
    std::filesystem::path data = folder / L"logs";
    NVSDK_NGX_Result made = NVSDK_NGX_D3D12_Init_with_ProjectID(kProject, NVSDK_NGX_ENGINE_TYPE_CUSTOM, kVersion,
                                                                data.c_str(), device, &info);
    if (NVSDK_NGX_FAILED(made)) {
        LOGR("DLSS: not for this graphics card (%08X)", unsigned(made));
        return false;
    }
    g_device = device;
    if (NVSDK_NGX_FAILED(NVSDK_NGX_D3D12_GetCapabilityParameters(&g_parameters))) g_parameters = nullptr;
    return g_parameters != nullptr;
}

bool Ensure(const temporal::Frame& f) {
    if (g_feature) return g_from == f.from && g_to == f.to;
    NVSDK_NGX_DLSS_Create_Params p{};
    p.Feature = {.InWidth = f.from.w,
                 .InHeight = f.from.h,
                 .InTargetWidth = f.to.w,
                 .InTargetHeight = f.to.h,
                 .InPerfQualityValue = kQualities[std::min<size_t>(upscaling::g_quality, std::size(kQualities) - 1)]};
    p.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_DepthInverted |
                             NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;
    NVSDK_NGX_Result made = NGX_D3D12_CREATE_DLSS_EXT(f.list, 1, 1, &g_feature, g_parameters, &p);
    if (NVSDK_NGX_FAILED(made)) {
        g_feature = nullptr;
        LOGE("DLSS: no upscaler for %ux%u to %ux%u (%08X)", f.from.w, f.from.h, f.to.w, f.to.h, unsigned(made));
        return false;
    }
    g_from = f.from;
    g_to = f.to;
    LOGR("DLSS: %ux%u to %ux%u", f.from.w, f.from.h, f.to.w, f.to.h);
    return true;
}

}  // namespace

namespace dlss {

bool Available(ID3D12Device* device) {
    if (!device || !Start(device)) return false;
    int available = 0;
    NVSDK_NGX_Result got = g_parameters->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &available);
    return NVSDK_NGX_SUCCEED(got) && available;
}

bool Upscale(const temporal::Frame& f) {
    if (!Start(f.device) || !Ensure(f)) return false;
    NVSDK_NGX_D3D12_DLSS_Eval_Params p{};
    p.Feature.pInColor = f.colour;
    p.Feature.pInOutput = f.output;
    p.pInDepth = f.depth;
    p.pInMotionVectors = f.motion;
    p.pInBiasCurrentColorMask = f.passing;
    p.InJitterOffsetX = f.jitter[0];
    p.InJitterOffsetY = f.jitter[1];
    p.InRenderSubrectDimensions = {f.from.w, f.from.h};
    p.InReset = f.reset;
    p.InMVScaleX = p.InMVScaleY = 1;
    p.InFrameTimeDeltaInMsec = f.milliseconds;
    NVSDK_NGX_Result done = NGX_D3D12_EVALUATE_DLSS_EXT(f.list, g_feature, g_parameters, &p);
    static bool told = false;
    if (NVSDK_NGX_FAILED(done) && !std::exchange(told, true)) LOGE("DLSS: failed (%08X)", unsigned(done));
    return NVSDK_NGX_SUCCEED(done);
}

void Reset() {
    if (g_feature) NVSDK_NGX_D3D12_ReleaseFeature(g_feature);
    g_feature = nullptr;
}

}  // namespace dlss

#else

namespace dlss {
bool Available(ID3D12Device*) { return false; }
bool Upscale(const temporal::Frame&) { return false; }
void Reset() {}
}  // namespace dlss

#endif
