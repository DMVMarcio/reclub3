#pragma once

// Ready settings of the picture, from the console's to everything on. They leave alone what is the player's own: the
// monitor, the resolution, the frame rate, the display's size, the language and the controls.
namespace launcher::profiles {

enum Profile { kOriginal, kLight, kBalanced, kComplete, kUltra, kCustom };
constexpr int kReady = kCustom;  // how many there are to choose from

Profile Now();                 // the one the settings are at, kCustom for none
void Choose(Profile profile);  // saves. kCustom goes back to the player's own, as they were before the last choice
bool HasCustom();
bool Runs(Profile profile);
Profile Recommended();          // for this graphics card
float Weight(Profile profile);  // 0 to 1, how much it asks of the computer

}  // namespace launcher::profiles
