#pragma once
#include "xdk/hle.h"

// Networking menu helpers: hide defunct Xbox Live UI and add native "Connect by IP" entry.
namespace net_menu {

constexpr uint32_t kConnectByIpRow = 0x4D43FF01;

// Opens the game's native on-screen keyboard pre-filled with join_ip.
void OpenConnectByIp(X86Context& ctx);

}  // namespace net_menu
