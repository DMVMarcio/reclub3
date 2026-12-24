#pragma once

namespace input {
struct Pad;
}

// The keyboard as the first controller. Bindings are in the settings file's [keyboard] table: an Xbox control and the
// keys that press it, by the names in keyboard.cpp, comma separated.
namespace keyboard {

void Load(const void* table);  // toml::table, for GameInfo::load
void Save(void* table);        // toml::table, for GameInfo::save
void Apply(int port, input::Pad& pad);

}  // namespace keyboard
