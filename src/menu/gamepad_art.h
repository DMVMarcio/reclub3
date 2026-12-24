#pragma once
#include <imgui.h>

// A drawing of the console's controller, made for the port.
namespace gamepad_art {

// where its parts are, from the drawing's centre and in its own units: it is about 314 wide and 250 high
constexpr ImVec2 kLeftStick{-110, -45}, kRightStick{52, 25}, kDpad{-56, 15};
constexpr ImVec2 kBack{-139, -1}, kStart{-117, 18};
constexpr ImVec2 kX{75, -45}, kY{102, -72}, kB{129, -45}, kA{102, -18}, kBlack{131, 5}, kWhite{103, 32};
constexpr ImVec2 kLeftTrigger{-104, -122}, kRightTrigger{104, -122};
constexpr float kStickRadius = 28, kButtonRadius = 13, kDpadRadius = 35, kDpadArm = 26;

void Draw(ImDrawList* list, ImVec2 center, float scale, float alpha);

}  // namespace gamepad_art
