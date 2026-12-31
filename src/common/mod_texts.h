#pragma once
#include <filesystem>
#include <vector>

// The texts of mods for the PS2 version (fonts/mcstrings01.strtbl and so on). The Xbox version has them all in one
// table, of its own words for its buttons: what a mod changed in the others goes into a copy of that one.
namespace mod_texts {

// Whether a file is one of those tables.
bool IsTable(const std::filesystem::path& file);

// `mods`: the folders that stand for the disc, the first goes before. Once the kernel has the game's folder. Whether
// there is anything in `to`, laid out as on the disc.
bool Join(const std::vector<std::filesystem::path>& mods, const std::filesystem::path& to);

}  // namespace mod_texts
