#pragma once
#include <imgui.h>

#include <string_view>

// A drawing of a controller of today, made for the port: the console's black and white buttons are the bumpers of one.
// Its buttons carry what the player's own has (input/pad_signs.h).
namespace gamepad_art {

// where its parts are, from the drawing's centre and in its own units: it is about 330 wide and 252 high
constexpr ImVec2 kLeftTrigger{-84, -116}, kRightTrigger{84, -116}, kLeftBumper{-84, -96}, kRightBumper{84, -96};
constexpr ImVec2 kLeftStick{-90, -36}, kRightStick{46, 20}, kDpad{-46, 20};
constexpr ImVec2 kView{-25, -38}, kMenu{25, -38};
constexpr ImVec2 kY{90, -64}, kB{118, -36}, kA{90, -8}, kX{62, -36};
constexpr float kStickRadius = 25, kStickRing = 31, kButtonRadius = 12.5f, kDpadRadius = 31, kDpadArm = 25;

void Draw(ImDrawList* list, ImVec2 center, float scale);

ImVec2 PartOf(std::string_view id);  // the middle of a control or a stick, from the drawing's centre

// The sign of one of its parts, by the control's name in input/controls.h or a stick by "left_stick": as tall as height
void Sign(ImDrawList* list, std::string_view id, ImVec2 middle, float height, float alpha = 1);

}  // namespace gamepad_art
