#pragma once
#include <cstdint>
#include <vector>

struct X86Context;

// The rivals of a room: which cars they drive, and the career's, who are challenged by everybody or by nobody.
namespace net_rivals {

constexpr int32_t kAnyCar = -1;

constexpr uint32_t kMost = 7;  // a race has eight places

// Rivals are drawn by how fast the players' cars are
void TellLevel(X86Context& ctx);  // of the car here, to the room
int RoomLevel();                  // that they should have, 0 to 200, or -1 for the game's own choice

// Gives a config as many rivals as asked for, drawn as the arcade does it: cars about as fast as the player's own, or
// all of them the one that was chosen.
void Draw(X86Context& ctx, uint32_t config, uint32_t count, int32_t car = kAnyCar);

// The rivals of a race of the save here, which the game has just put into a config, drawn again for the cars of the
// room. The save keeps those it had
void Balance(X86Context& ctx, uint32_t config, uint32_t entry);

uint32_t FlashOf(uint32_t player);  // where it says that the car's lights flash, 0 without a car

// Of the races against one who stands in the city, which are run one after the other for points
std::vector<uint16_t> SeriesRaces();                                 // the next one of each that is open
bool PrepareSeries(X86Context& ctx, uint32_t next, uint16_t event);  // before a race; false for any other
bool SeriesWon(uint16_t event);                                      // counts the race just won. False for any other
bool InSeries();                                                     // one has begun and is not over

}  // namespace net_rivals
