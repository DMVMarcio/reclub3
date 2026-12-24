#pragma once
#include "xdk/hle.h"

// The wall the main menu is written on. The game draws its menu into a texture and the texture on a rectangle in the
// city, so what the port draws into it is in the scene like the rest.
namespace menu_wall {

void LoadTexture();                // once ImGui's texture has everything
void MoveCloser(X86Context& ctx);  // the camera, straight ahead, until the wall is as high as the picture

}  // namespace menu_wall
