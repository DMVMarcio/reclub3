#pragma once
#include <filesystem>
#include <vector>

// Windows' own windows and services for files.
namespace launcher::files {

enum class Kind { Zip, Folder };
std::vector<std::filesystem::path> Choose(Kind kind);  // by the player, none when they leave
void Show(const std::filesystem::path& folder);        // in the Explorer; made when it is not there
bool Recycle(const std::filesystem::path& folder);     // into the recycle bin; false when it is still there

}  // namespace launcher::files
