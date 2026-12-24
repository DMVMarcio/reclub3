#pragma once
#include <string>
#include <vector>

namespace input {
struct Pad;
}

// The keyboard as the first controller. Bindings are in the settings file's [keyboard] table: an Xbox control and the
// keys that press it, by the names in key_names.cpp, comma separated.
namespace keyboard {

void Load(const void* table);  // toml::table, for GameInfo::load
void Save(void* table);        // toml::table, for GameInfo::save
void Apply(int port, input::Pad& pad);

// Rebinding, from any thread. The caller saves the settings.
std::vector<std::string> Keys(const std::string& control);  // names of the keys that press it
// The next key pressed becomes the control's; Escape or a controller's button leaves it as it was. The game gets no
// input until then.
void Capture(const std::string& control);
bool Capturing(const std::string& control);
bool CaptureEnded();  // true once after each capture
void RestoreDefaults();

}  // namespace keyboard
