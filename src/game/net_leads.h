#pragma once
#include <cstdint>

struct X86Context;

// The rivals who drive about the career's city, and take whoever flashes the lights at them to the start of their race.
// In a room the host says whom they lead: it hears of every flash, has all computers begin the same way there, and tells
// them once the player it is for has come to the start. Only then does that player's computer ask for the race.
namespace net_leads {

void Tick(X86Context& ctx, uint32_t stage);

}  // namespace net_leads
