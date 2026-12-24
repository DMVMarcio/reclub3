#pragma once
#include <string>
#include <vector>

namespace input {
struct Pad;
}

// The keyboard and the mouse's buttons as the first controller. Bindings are in the settings file's [keyboard] table:
// a control and the keys that press it, by the names in key_names.cpp, comma separated. Any thread may call these;
// whoever changes a binding saves the settings.
namespace keyboard {

void Load(const void* settings);  // toml::table
void Save(void* settings);        // toml::table
void Apply(input::Pad& pad);

std::vector<std::string> Keys(size_t control);  // names of the keys that press it
void Rebind(size_t control, const std::string& key);
void RestoreDefaults();

// a key that can be bound and is down, empty for none. Shift, Ctrl and Alt come as either side's
std::string PressedKey();

}  // namespace keyboard
