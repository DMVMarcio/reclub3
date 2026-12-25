#pragma once
#include <imgui.h>

#include "xdk/hle.h"

// The wall the main menu is written on. The game draws its menu into a texture and the texture on a rectangle in the
// city, so what the port draws into it is in the scene like the rest.
namespace menu_wall {

void LoadTexture();                // once ImGui's texture has everything
ImVec2 OnWall(ImVec2 point);       // where on the texture a point of the window is, 0 to 1 across and down
void MoveCloser(X86Context& ctx);  // the camera, straight ahead, until the wall is as high as the picture

// any thread: whether the data is that of the wall's texture
bool IsTexture(uint32_t data);

// any thread: the scale a target is made at, more than the picture's for the wall's texture. guest_height: the target's
float TargetScale(uint32_t data, uint32_t guest_height, float scale);

}  // namespace menu_wall
