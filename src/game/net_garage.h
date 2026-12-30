#pragma once
#include <cstdint>

struct X86Context;

// The garages of the streets, in the city of a network game: its doors open, and the player comes out of one to the
// same city and the same session.
namespace net_garage {

void Tick(X86Context& ctx, uint32_t stage);

}  // namespace net_garage
