#pragma once
#include <cstdint>

struct X86Context;

// The cars that others of the room come out of the garage with. The game loads a player's car with the city, so that
// showing a new one takes a load, which PARTY NEW CARS leaves out until the next.
namespace net_new_cars {

void Tick(X86Context& ctx, uint32_t screen);
int Take(uint32_t config, uint32_t local_slot);  // into a game config; the last one whose car is another, or -1

}  // namespace net_new_cars
