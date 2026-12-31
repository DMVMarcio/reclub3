#pragma once
#include <atomic>
#include <cstdint>
#include <filesystem>

// The files of a mod for the PS2 version, made the Xbox's.
namespace ps2 {

// Whether a file, by its path in the mod, is one that ConvertFolder makes the Xbox's.
bool Convertible(const std::filesystem::path& file);

struct Report {
    uint32_t made = 0;
    uint32_t kept = 0;  // those already there and up to date
    uint32_t failed = 0;
};
// How far the folder being converted is, in files.
struct Progress {
    std::atomic<uint32_t> done = 0, all = 0;
};
inline Progress g_progress;

// All of a mod's into `to`, laid out as on the disc.
Report ConvertFolder(const std::filesystem::path& mod, const std::filesystem::path& to);

}  // namespace ps2
