#pragma once
#include <atomic>
#include <cstdint>

// The city drawn smaller than the picture and enlarged to it, for graphics cards that cannot keep up.
namespace upscaling {

// FSR 3 and DLSS gather several frames, so they smooth edges as well; FSR 1 works on each picture by itself
enum Method : uint32_t { kOff, kFsr1, kFsr3, kDlss, kMethods };
inline uint32_t g_method = kOff;

// how much smaller each side is, as AMD and NVIDIA name them
inline constexpr float kFractions[] = {1, 1 / 1.5f, 1 / 1.7f, 1 / 2.0f, 1 / 3.0f};
inline constexpr const char* kQualities[] = {"NATIVE", "QUALITY", "BALANCED", "PERFORMANCE", "ULTRA PERFORMANCE"};
inline uint32_t g_quality = 1;

// what the renderer and the graphics card in use can run, found out as the renderer starts
inline std::atomic<bool> g_available[kMethods] = {true, true, false, false};

// the one chosen, or the nearest that runs here
inline uint32_t Usable() {
    uint32_t method = g_method < kMethods ? g_method : uint32_t(kOff);
    while (!g_available[method]) method--;
    return method;
}

}  // namespace upscaling
