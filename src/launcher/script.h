#pragma once
#include <imgui.h>

// Test runs of the launcher: MC3_LAUNCHER="2:600,300 4:900,200:hover 6:play" clicks at a place of the layout that many
// seconds after it opens, points at one, or starts the game; 5:-3:wheel turns the wheel. 3:144:dpi is a monitor of 150%,
// a message of Windows' that nobody else may send. MC3_LAUNCHER=0 leaves the launcher out.
namespace launcher::script {

bool Running();
bool LeftOut();
float Dpi();             // the monitor's, once it is time for it to change; 0 otherwise
bool Feed(float scale);  // before each frame's NewFrame; true when it is time to start the game

}  // namespace launcher::script
