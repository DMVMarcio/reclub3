#pragma once
#include <array>
#include <cstddef>
#include <string_view>

#include "core/input.h"

// The controls of the console's controller, by the names used in the settings file and in MC3_INPUT.
namespace controls {

enum Kind { Digital, Analog, Stick };
struct Control {
    const char* id;
    Kind kind;
    int index;  // bit of Pad::buttons, slot of Pad::analog, or stick axis: lx ly rx ry
    int sign;   // of a stick's direction
};
inline constexpr std::array<Control, 24> kAll = {{
    {"dpad_up", Digital, 0, 0},
    {"dpad_down", Digital, 1, 0},
    {"dpad_left", Digital, 2, 0},
    {"dpad_right", Digital, 3, 0},
    {"start", Digital, 4, 0},
    {"back", Digital, 5, 0},
    {"left_thumb", Digital, 6, 0},
    {"right_thumb", Digital, 7, 0},
    {"a", Analog, 0, 0},
    {"b", Analog, 1, 0},
    {"x", Analog, 2, 0},
    {"y", Analog, 3, 0},
    {"black", Analog, 4, 0},
    {"white", Analog, 5, 0},
    {"left_trigger", Analog, 6, 0},
    {"right_trigger", Analog, 7, 0},
    {"left_stick_left", Stick, 0, -1},
    {"left_stick_right", Stick, 0, 1},
    {"left_stick_up", Stick, 1, 1},
    {"left_stick_down", Stick, 1, -1},
    {"right_stick_left", Stick, 2, -1},
    {"right_stick_right", Stick, 2, 1},
    {"right_stick_up", Stick, 3, 1},
    {"right_stick_down", Stick, 3, -1},
}};
constexpr size_t kCount = kAll.size();

constexpr size_t Index(std::string_view id) {  // kCount for an unknown one
    size_t i = 0;
    while (i < kCount && id != kAll[i].id) i++;
    return i;
}

float Amount(const input::Pad& pad, size_t control);  // how far it is pressed, 0 to 1
// on top of what the pad has: the stronger of two presses of a button, the sum on a stick
void Press(input::Pad& pad, size_t control, float amount = 1.0f);

}  // namespace controls
