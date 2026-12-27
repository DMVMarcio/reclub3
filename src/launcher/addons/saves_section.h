#pragma once
#include <imgui.h>

#include <filesystem>

namespace launcher::saves_section {

void Draw(ImVec2 from, ImVec2 size);
bool Take(const std::filesystem::path& dropped);

}  // namespace launcher::saves_section
