#pragma once
#include <cstdint>

namespace input {
struct Pad;
}

// What the room of the players tells over the game: who is still loading, what somebody proposes, to be answered on the
// spot, and what has come of a race.
namespace room_notices {

void Draw(bool panel_open);
void Pad(input::Pad& pad);                 // LB+A and LB+B answer
bool Message(uint32_t msg, uintptr_t wp);  // F1 and F2 do too; true takes it

}  // namespace room_notices
