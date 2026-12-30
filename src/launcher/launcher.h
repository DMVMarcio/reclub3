#pragma once

// The window before the game: ready profiles, every option of the port, the controls and the download of DLSS. It
// writes the same settings as the game's own menu, and closes before the game starts.
namespace launcher {

bool Open();  // it is on the screen, and nothing of the game is in memory
bool Run();   // until the player starts the game; false when they leave instead

}  // namespace launcher
