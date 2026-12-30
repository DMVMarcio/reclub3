#pragma once
#include <cstdint>

struct X86Context;

namespace garage_limits {

// Adds to the wheel lists of a car's movie the sizes the game has and does not offer for it
void Extend(X86Context& ctx, uint32_t swf);

// The lower heights have no text among the game's: said as the others, in inches
void NameHeight(X86Context& ctx, uint32_t garage);

}  // namespace garage_limits
