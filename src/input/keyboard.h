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

// In a menu some keys do what they do in every other program, whatever they drive with: Enter picks, Escape goes back,
// W A S D are the arrows, and Page Up and Down stand in for the triggers under W and S. The title waits for Start.
enum class Place { Driving, Title, Menu };
void SetPlace(Place place);

std::vector<std::string> Keys(size_t control);  // names of the keys that press it
// the one to show for it: the first of them, empty for none. While the player types a text, what does its work there
std::string MainKey(size_t control);
uint32_t Version();  // another one when MainKey may answer something else
void Rebind(size_t control, const std::string& key);
void RestoreDefaults();

// The keys of the left stick turn it bit by bit, as a thumb does, or all the way at once
bool GradualSteering();
void SetGradualSteering(bool on);

// whose keys count, an HWND: null for the game's window, the only one but for the launcher's
void Follow(void* window);

// a key that can be bound and is down, empty for none. Shift, Ctrl and Alt come as either side's
std::string PressedKey();

}  // namespace keyboard
