#pragma once
#include <cstdint>

#include "xdk/hle.h"

// Networking menu helpers: hide defunct Xbox Live UI, add native "Connect by IP",
// synchronize host race/AI vehicle configs to guests, and coordinate Co-op Career mode setup.
namespace net_menu {

constexpr uint32_t kConnectByIpRow = 0x4D43FF01;

// Opens the game's native on-screen keyboard pre-filled with join_ip.
void OpenConnectByIp(X86Context& ctx);

// Whether a network city is to be the career's, which takes a save and the option for it.
bool CareerWanted();

// True when the current multiplayer session is Co-op Career (open world or Career race/tournament),
// and false for all Arcade System Link modes (Circuit, Ordered, Unordered, CTF, Paint, Tag, etc.).
bool IsCareerSession();

// True while RaceManager::LoadRace (0x1C13E0) is loading a multiplayer session (even while cfg+0x108
// is temporarily cleared to 0 so native CareerCruiseMode Hookmen, beacons, and garage triggers load).
bool IsLoadingNetworkSession();

// In the host's lobby: the rivals of an arcade race again for the cars of those who come in
void KeepRivals(X86Context& ctx);

// Marks whether the next multiplayer race launch is a Co-op Career event (with its party::RaceKey) or Arcade.
void SetPendingCareerRace(uint16_t race, uint8_t opponents);
void ClearPendingCareerRace();
uint16_t ActiveCareerRace();

}  // namespace net_menu
