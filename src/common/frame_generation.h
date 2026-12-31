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

// FSR 3's on any card with Direct3D 12, DLSS's on the RTX 40 and 50 series, whose makers of pictures it needs
enum Method : uint32_t { kFsr3, kDlss, kMethods };
inline constexpr const char* kMethodNames[kMethods] = {"FSR 3", "DLSS"};
inline uint32_t g_method = kDlss;
inline uint32_t g_pictures = 1;  // for each frame of the game, which DLSS alone can make more than one of

// the renderer and the graphics card in use can, found out as the renderer starts
inline std::atomic<bool> g_available{false};
inline std::atomic<bool> g_dlss{false};  // of the two above, the second as well
inline std::atomic<uint32_t> g_most{1};  // pictures DLSS makes for a frame here
inline Method UsableMethod() { return g_dlss && g_method == kDlss ? kDlss : kFsr3; }
inline Mode Usable() { return g_available ? Mode(std::min(g_mode, uint32_t(kAlways))) : kOff; }

inline std::atomic<bool> g_working{false};  // it does now

}  // namespace frame_generation
