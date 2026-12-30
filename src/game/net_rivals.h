#pragma once
#include <cstdint>
#include <vector>

struct X86Context;

// The rivals of a room: which cars they drive, and the career's, who are challenged by everybody or by nobody.
namespace net_rivals {

constexpr int32_t kAnyCar = -1;

// Gives a config as many rivals as asked for, drawn as the arcade does it: cars about as fast as the player's own, or
// all of them the one that was chosen.
void Draw(X86Context& ctx, uint32_t config, uint32_t count, int32_t car = kAnyCar);

// Of the races against one who stands in the city, which are run one after the other for points
std::vector<uint16_t> SeriesRaces();                                 // the next one of each that is open
void PrepareSeries(X86Context& ctx, uint32_t next, uint16_t event);  // before a race; does nothing for any other
bool SeriesWon(uint16_t event);                                      // counts the race just won. False for any other
bool InSeries();                                                     // one has begun and is not over

}  // namespace net_rivals
