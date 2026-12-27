#pragma once

#include <cstdint>

struct X86Context;

namespace net_npcs {

void Tick(uint32_t stage, uint32_t screen);
void SyncPeople(X86Context& ctx, uint32_t people);
void Reset();

}  // namespace net_npcs
