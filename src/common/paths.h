#pragma once
#include <filesystem>
#include <string>

namespace paths {

std::string Utf8(const std::filesystem::path& path);
std::filesystem::path From(const std::string& utf8);                        // with backslashes, however it was typed
bool Same(const std::filesystem::path& a, const std::filesystem::path& b);  // one place, there or not

}  // namespace paths
