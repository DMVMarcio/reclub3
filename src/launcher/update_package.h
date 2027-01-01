#pragma once
#include <atomic>
#include <filesystem>
#include <string>

// What a release is packed in for this system, and how it takes the place of the one running: windows/update_package.cpp
// and linux/update_package.cpp.
namespace launcher::update_package {

enum class Fit { None, Maybe, Yes };
Fit FitOf(const std::string& lower_name);  // of a release's file, by its name in small letters
extern const wchar_t* const kFile;         // what it is kept as
bool Extract(const std::filesystem::path& package, const std::filesystem::path& to, const std::atomic<bool>& cancel);
// over the program's own files, never the player's (assets, saves, settings, mods), and starts it again: on Windows
// once this one has ended
bool Apply(const std::filesystem::path& extracted, const std::filesystem::path& work);

}  // namespace launcher::update_package
