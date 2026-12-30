#pragma once
#include <cstdint>
#include <optional>

#include "common/net_motion.h"

struct X86Context;

// The player here comes back to the shared city alone, by a load of its own, while the others go on driving.
namespace net_reload {

void Expect(std::optional<net_motion::Pose> place);  // a load that has been asked for already; the car goes to place
void Now(X86Context& ctx);                           // the same city anew, with the car where it is
bool Underway();
void Loads();  // a city or a race begins to load: a fast load leaves no frame between two cities to see it by
bool Tick(X86Context& ctx, uint32_t stage);  // true in the frame the car is back

}  // namespace net_reload
