#pragma once
#include <cstdint>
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
bool Apply(input::Pad& pad);      // true when a key presses something

std::vector<std::string> Keys(size_t control);  // names of the keys that press it
std::string MainKey(size_t control);            // the first of them, empty for none
uint32_t Version();                             // grows with each change of a binding
void Rebind(size_t control, const std::string& key);
void RestoreDefaults();

// The keys of the left stick turn it bit by bit, as a thumb does, or all the way at once
bool GradualSteering();
void SetGradualSteering(bool on);

// a key that can be bound and is down, empty for none. Shift, Ctrl and Alt come as either side's
std::string PressedKey();

}  // namespace keyboard
