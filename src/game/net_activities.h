#pragma once
#include <cstdint>

struct X86Context;

// What the room has agreed on is done here as on every other computer of it: a race of the career begun, its prize
// given, everybody back in the city or the lobby.
namespace net_activities {

void Tick(X86Context& ctx, uint32_t stage);

}  // namespace net_activities
