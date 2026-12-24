#pragma once
#include <string>
#include <vector>

namespace input {
struct Pad;
}

// Which button of a real controller presses each control of the console's, in the settings file's [controller] table,
// by the names in controls.h on both sides. Shared by every controller. Any thread may call these; whoever changes a
// binding saves the settings.
namespace controller {

void Load(const void* settings);  // toml::table
void Save(void* settings);        // toml::table
void Apply(input::Pad& pad);      // untouched while the bindings are the defaults

std::vector<std::string> Buttons(size_t control);  // names of what presses it
void Rebind(size_t control, const std::string& button);
void RestoreDefaults();

std::string PressedButton(const input::Pad& pad);  // pushed far enough to mean it, empty for none

}  // namespace controller
