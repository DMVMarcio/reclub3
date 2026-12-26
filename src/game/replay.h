#pragma once
#include <optional>

// The game's replay of a race
namespace replay {

bool Running();  // one is shown, also while its menu is open

// seconds the frame that begins lasts in the replay, and waits for it to be due; nothing outside of one
std::optional<float> NextStep();

}  // namespace replay
