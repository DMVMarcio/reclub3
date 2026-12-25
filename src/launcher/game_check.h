#pragma once
#include "app/app.h"

// Whether the player's copy of the game is where it should be. Read on a thread of its own: it takes its fingerprint.
namespace launcher::game_check {

void Look();
bool Known();
app::GameThere Get();  // the last answer
void OpenFolder();     // in Windows, made if there is none

}  // namespace launcher::game_check
