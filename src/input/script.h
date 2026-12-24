#pragma once

namespace input {
struct Pad;
}

// Test runs without anyone at the controls: MC3_INPUT="12:start 14.5:a 20:right_trigger:5" presses a control of the
// controller at that many seconds after the first poll, for 0.15 seconds or the length given. "30:key_g" presses the
// key G, by the names in key_names.cpp.
namespace script {

void Press(input::Pad& pad);  // what is held now
bool KeyDown(int vk);

}  // namespace script
