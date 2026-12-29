#pragma once
#include <cstdint>

#include "xdk/hle.h"

// Networking menu helpers: hide defunct Xbox Live UI, add native "Connect by IP",
// synchronize host race/AI vehicle configs to guests, and coordinate Co-op Career mode setup.
namespace net_menu {

constexpr uint32_t kConnectByIpRow = 0x4D43FF01;
constexpr uint32_t kReturnCareerCruiseRow = 0x4D43FF02;

// Opens the game's native on-screen keyboard pre-filled with join_ip.
void OpenConnectByIp(X86Context& ctx);

// Ensures the city AI road graph ([0x5587E0]) is allocated and loaded for the active city.
void EnsureAiRoadGraph(X86Context& ctx);

// Evaluates native MC3 Career triggers & unlock scripts for the local save (e.g. unlocking initial San Diego
// rivals/races after buying a 1st car on a brand-new save) without clobbering System Link network fields.
void RefreshCareerProgression(X86Context& ctx, uint32_t city);

// True when the current multiplayer session is Co-op Career (open world or Career race/tournament),
// and false for all Arcade System Link modes (Circuit, Ordered, Unordered, CTF, Paint, Tag, etc.).
bool IsCareerSession();

// True while RaceManager::LoadRace (0x1C13E0) is loading a multiplayer session (even while cfg+0x108
// is temporarily cleared to 0 so native CareerCruiseMode Hookmen, beacons, and garage triggers load).
bool IsLoadingNetworkSession();

// Marks whether the next multiplayer race launch is a Co-op Career event (with real event_id) or Arcade.
void SetPendingCareerRace(uint16_t event_id, uint8_t city, uint8_t opponents);
void ClearPendingCareerRace();
uint16_t ActiveCareerEventId();

}  // namespace net_menu
