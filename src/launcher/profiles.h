#pragma once
#include <cstdint>
#include <string>

// Ready settings of the picture, from the console's to everything on, and the player's own (own_profiles.h). The ready
// ones leave alone what is the player's: the monitor, the resolution, the frame rate, the display's size, the language
// and the controls.
namespace launcher::profiles {

// Profiles go by number: the ready ones, then the player's from kReady on
enum Profile { kNone = -1, kOriginal, kLight, kBalanced, kComplete, kUltra, kReady };

int Count();          // of the player's own
int Now();            // the one the settings are at, kNone for settings that are nobody's
void Choose(int id);  // saves. Settings that are nobody's are kept among the player's own
void ShowOriginal();  // the console's picture alone, with the player's frame rate and camera. Saves nothing
bool Runs(int id);
Profile Recommended();  // for this graphics card
float Weight(int id);   // 0 to 1, how much it asks of the computer

int Create(const std::string& name, uint32_t color);  // of the settings as they are, and chosen
void Remove(int id);                                  // one of the player's own

}  // namespace launcher::profiles
