#pragma once

// The game's pictures of the controller's buttons drawn anew: sharp, and as on a PlayStation controller when the player
// has one (input/pad_signs.h). The renderer draws ours where the game uses its own, which stay as they are in its memory:
// the small pictures of its menus, and the signs on the pages of its font.
namespace button_pictures {

void Init();  // before the renderer starts

}  // namespace button_pictures
