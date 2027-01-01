#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>

// Pictures made between two frames of the game, for screens faster than the computer
namespace frame_generation {

// Automatic rests while the game itself keeps up with the monitor: with vertical sync it would halve its real frames
enum Mode : uint32_t { kOff, kAutomatic, kAlways, kModes };
inline constexpr const char* kNames[kModes] = {"OFF", "AUTOMATIC", "ALWAYS"};
inline uint32_t g_mode = kOff;

// FSR 3's on any card, with Direct3D 12 or Vulkan, DLSS's on the RTX 40 and 50 series, whose makers of pictures it needs
enum Method : uint32_t { kFsr3, kDlss, kMethods };
inline constexpr const char* kMethodNames[kMethods] = {"FSR 3", "DLSS"};
inline uint32_t g_method = kDlss;
inline uint32_t g_pictures = 1;  // for each frame of the game; 0 is three shown for every two frames, by FSR 3 alone
inline constexpr uint32_t kMostFsr3 = 3;

// the renderer and the graphics card in use can, found out as the renderer starts
inline std::atomic<bool> g_available{false};
inline std::atomic<bool> g_dlss{false};  // of the two above, the second as well
inline std::atomic<uint32_t> g_most{1};  // pictures DLSS makes for a frame here
inline Method UsableMethod() { return g_dlss && g_method == kDlss ? kDlss : kFsr3; }
inline Mode Usable() { return g_available ? Mode(std::min(g_mode, uint32_t(kAlways))) : kOff; }

inline std::atomic<bool> g_working{false};  // it does now

// as many as the method in use can
inline uint32_t Least() { return UsableMethod() == kDlss ? 1 : 0; }
inline uint32_t Most() { return UsableMethod() == kDlss ? std::max(g_most.load(), 1u) : kMostFsr3; }
inline uint32_t Pictures() { return std::clamp(g_pictures, Least(), Most()); }
inline const char* MultiplierName() {
    constexpr const char* kNames[] = {"1.5X", "2X", "3X", "4X", "5X", "6X"};
    return kNames[std::min(size_t(Pictures()), std::size(kNames) - 1)];
}
inline float Multiplier() { return Pictures() ? float(Pictures() + 1) : 1.5f; }

}  // namespace frame_generation
