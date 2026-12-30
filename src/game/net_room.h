#pragma once
#include <cstdint>

struct X86Context;

// The game's side of the room (src/common/party.h), each turn of the main loop: the room follows the game's own
// session, and is told where the player is.
namespace net_room {

void Tick(X86Context& ctx, uint32_t stage, uint32_t screen);

}  // namespace net_room
