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

// the renderer and the graphics card in use can, found out as the renderer starts
inline std::atomic<bool> g_available{false};
inline Mode Usable() { return g_available ? Mode(std::min(g_mode, uint32_t(kAlways))) : kOff; }

inline std::atomic<bool> g_working{false};  // it does now

}  // namespace frame_generation
