#include "common/volume.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>

#include "xdk/dsound.h"

namespace {

float g_test = 1;
std::atomic<void (*)(float*, uint32_t)> g_mixed{nullptr};

// Squared, as the ear hears it: half of the slider sounds about half as loud. A change goes over a block, or it clicks
void Scale(float* bins, uint32_t frames) {
    if (const auto mix = g_mixed.load()) mix(bins, frames);
    static float last = -1;
    const float part = float(std::min(volume::g_whole, 100u)) / 100;
    const float to = part * part * g_test, from = last < 0 ? to : last;
    last = to;
    if (from == 1 && to == 1) return;
    for (uint32_t i = 0; i < frames; i++, bins += dsound::kMixBins) {
        const float level = from + (to - from) * float(i + 1) / float(frames);
        std::for_each(bins, bins + dsound::kMixBins, [level](float& sample) { sample *= level; });
    }
}

}  // namespace

namespace volume {

void SetMixed(void (*mix)(float*, uint32_t)) { g_mixed = mix; }

void Init() {
    if (const char* percent = std::getenv("MC3_VOLUME"))
        g_test = std::clamp(float(std::atof(percent)) / 100, 0.0f, 1.0f);
    dsound::SetMixHook(Scale);
}

}  // namespace volume
