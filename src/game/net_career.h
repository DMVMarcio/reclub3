#pragma once
#include <cstdint>

#include "common/party.h"

struct X86Context;

// The career's city played by a room: which races each save has open, and going to one and back with everybody.
namespace net_career {

constexpr uint32_t kReturnRow = 0x4D43FF02;  // of the pause menu and the one after a race, picked in options_menu.cpp

void Tick(X86Context& ctx, uint32_t stage, uint32_t screen);

// On this computer only: the room has already agreed. False when it cannot be done here.
// party::RaceKey, and the race as the save that has it knows it, for one that does not
bool Launch(X86Context& ctx, uint8_t city, uint16_t race, const party::CareerEntry& lent);
bool GoToCity(X86Context& ctx, uint8_t city);  // free roam, also from a race

// A race of the room's city, that this computer would start for itself alone: the room decides instead
bool Ours();                                    // whether it does so now
bool Allowed(X86Context& ctx, uint16_t event);  // by its number in the save here: every save is far enough
void Ask(X86Context& ctx, uint16_t event);      // tells the player why not, or has the room vote
void AskReturn(X86Context& ctx);                // everybody, back to the city
void AskAgain(X86Context& ctx);                 // everybody, the race from its start
bool CityOpen(uint8_t city);                    // in the save here, as last looked at
void LookAgain();                               // the save has changed
void CatchUp(X86Context& ctx, uint8_t city);    // what the save here has reached, as the city loads
bool Counts();                                  // the race underway is one that the save here has open
bool Prize(X86Context& ctx, uint16_t race, bool already, int32_t& cash);  // of the room's race, when one has won it

}  // namespace net_career
