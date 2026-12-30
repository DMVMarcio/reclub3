#pragma once
#include <cstdint>

struct X86Context;

// Everyone of the room starts a network race at once: it stands still until the slowest computer has loaded it.
namespace net_start {

void Tick(X86Context& ctx, uint32_t stage);
bool Waiting();  // no time passes in the game meanwhile

}  // namespace net_start
