#pragma once

#include <cstdint>

struct X86Context;

// Smooth remote player vehicle synchronization using 40 Hz UDP snapshots, adaptive jitter buffering,
// cubic Hermite spline interpolation, orthonormalized orientation slerp, and damped dead-reckoning.
namespace net_cars {

void Tick(X86Context& ctx, uint32_t stage);
void Reset();

}  // namespace net_cars
