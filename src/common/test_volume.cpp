#include "common/test_volume.h"

#include <algorithm>
#include <cstdlib>

#include "xdk/dsound.h"

namespace {

float g_level = 1.0f;

void Scale(float* bins, uint32_t frames) {
    std::for_each(bins, bins + size_t(frames) * dsound::kMixBins, [](float& sample) { sample *= g_level; });
}

}  // namespace

namespace test_volume {

void Init() {
    const char* percent = std::getenv("MC3_VOLUME");
    if (!percent) return;
    g_level = std::clamp(float(std::atof(percent)) / 100.0f, 0.0f, 1.0f);
    dsound::SetMixHook(Scale);
}

}  // namespace test_volume
