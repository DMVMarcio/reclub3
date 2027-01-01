#include "upscale/dlss.h"

#ifdef MC3_DLSS

#include <algorithm>
#include <utility>

#include "common/upscaling.h"
#include "core/log.h"
#include "upscale/dlss_pictures.h"
#include "upscale/ngx.h"

namespace {

// for upscaling::kFractions
constexpr NVSDK_NGX_PerfQuality_Value kQualities[] = {
    NVSDK_NGX_PerfQuality_Value_DLAA, NVSDK_NGX_PerfQuality_Value_MaxQuality, NVSDK_NGX_PerfQuality_Value_Balanced,
    NVSDK_NGX_PerfQuality_Value_MaxPerf, NVSDK_NGX_PerfQuality_Value_UltraPerformance};

ngx::Started g_ngx;
NVSDK_NGX_Handle* g_feature = nullptr;
temporal::Size g_from{}, g_to{};  // it was made for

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
    const NVSDK_NGX_Result made = g_ngx.renderer->Create(f.list, g_ngx.parameters, p, &g_feature);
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

bool Available(const temporal::Device& device) {
    g_ngx = ngx::Start(device);
    if (!g_ngx.renderer) return false;
    int available = 0;
    NVSDK_NGX_Result got = g_ngx.parameters->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &available);
    return NVSDK_NGX_SUCCEED(got) && available;
}

bool Upscale(const temporal::Frame& f) {
    if (!g_ngx.renderer || !Ensure(f)) return false;
    const NVSDK_NGX_Result done = g_ngx.renderer->Upscale(f, g_ngx.parameters, g_feature);
    static bool told = false;
    if (NVSDK_NGX_FAILED(done) && !std::exchange(told, true)) LOGE("DLSS: failed (%08X)", unsigned(done));
    return NVSDK_NGX_SUCCEED(done);
}

void Reset() {
    if (g_feature) g_ngx.renderer->Release(g_feature);
    g_feature = nullptr;
}

void Stop() {
    Reset();
    dlss_pictures::Reset();
    g_ngx = {};
    ngx::Stop();
}

}  // namespace dlss

#else

namespace dlss {
bool Available(const temporal::Device&) { return false; }
bool Upscale(const temporal::Frame&) { return false; }
void Reset() {}
void Stop() {}
std::vector<std::string> Extensions(void*, void*) { return {}; }
}  // namespace dlss

#endif
