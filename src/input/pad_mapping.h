#pragma once
#include <string>

namespace input {
struct Device;
}

// Which button is which on controllers that nothing knows, or that the player has set up (input/pad_setup.h): by model,
// in the settings file's [controllers] table, in the notation of input::Map. Any thread may call these.
namespace pad_mapping {

void Load(const void* settings);  // toml::table
void Save(void* settings);        // toml::table

void Keep(const std::string& model, const std::string& mapping);

// GameInfo::mapping: the player's own, else a guess once the controller is used
std::string For(const input::Device& device, bool used);

}  // namespace pad_mapping
