#pragma once
#include <filesystem>
#include <vector>

#include "gpu/texturedumper.h"

// The names that PCSX2 gives the textures of the PS2 version, and packs made for it their pictures.
namespace pcsx2_names {

// what a picture of such a pack stands for here; adds nothing for any other name. For texturedumper::SetNames
void Find(const std::filesystem::path& file, std::vector<gpu::texturedumper::Use>& uses);

}  // namespace pcsx2_names
