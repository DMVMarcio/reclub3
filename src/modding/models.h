#pragma once
#include <filesystem>
#include <memory>
#include <string>

#include "modding/model.h"

// The models of mods, each read once. All of a mod's are read in the background as it starts, so that putting one in the
// city does not hold the game up.
namespace modding::models {

void Begin(const std::filesystem::path& mod);  // reads those in its folder
// waits for it if need be; null with the reason
std::shared_ptr<const model::Model> Find(const std::filesystem::path& file, std::string& why);
void Forget(const std::filesystem::path& mod);  // its files may have changed

}  // namespace modding::models
