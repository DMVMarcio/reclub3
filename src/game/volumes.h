#pragma once
#include "xdk/hle.h"

// The game's own volumes, which the launcher and the F10 panel set as its Audio Options do.
namespace volumes {

void Tick(X86Context& ctx);  // each turn of the game's main loop

}  // namespace volumes
