#pragma once
#include <cstdint>

struct X86Context;

namespace net_cars {

void Tick(X86Context& ctx, uint32_t stage);  // each turn of the game's main loop, with the stage manager's stage

}  // namespace net_cars
