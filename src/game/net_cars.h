#pragma once

#include <cstdint>

struct X86Context;

// Multiplayer vehicle synchronization:
// - Human players (slots 0..7): 40 Hz UDP MCV1 snapshots with Hermite + orthonormalized blend.
// - AI opponent bots (host -> guests): 40 Hz batched MCB1 UDP snapshots with guest AI suppression
//   (sub_001E4840), sender-clock alignment, cubic Hermite + quaternion Slerp, and real phInertialCS
//   velocity/angular-velocity updates.
namespace net_cars {

void Tick(X86Context& ctx, uint32_t stage);
void Reset();

}  // namespace net_cars
