#pragma once

#include <array>
#include <cstdint>

struct X86Context;

namespace net_garage {

struct ReturnPoint {
    bool valid = false;
    uint8_t city = 0xFF;
    std::array<float, 3> pos{};
};

void Tick(X86Context& ctx, uint32_t stage, uint32_t screen);
ReturnPoint SavedReturn();
void ClearReturn();

}  // namespace net_garage
