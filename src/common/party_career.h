#pragma once
#include <cstdint>
#include <vector>

#include "common/party.h"

// Which races of the career a room can start together, from what each member's save has open.
namespace party_career {

// Everyone's save has the city, and at least one has the race open now. The others have it too, or are further on: they
// have run it before, and help. Nobody is taken to a race that is still ahead of them.
struct Answer {
    bool yes = false;
    uint8_t held_by = party::kNoSlot;  // whose save is in the way
};
Answer CanStart(const party::Room& room, uint8_t city, uint16_t event);

struct Event : party::SyncCareerEvent {
    uint8_t owner = 0;  // a member whose race it is
    bool Tournament() const { return flags & 1; }
    bool Rival() const { return flags & 2; }
};
std::vector<Event> Events(const party::Room& room, uint8_t city);  // those it can start, of who is least far on first
int16_t RaceIndex(const party::Room& room, uint16_t event);        // in the city's own list, -1 when nobody knows

}  // namespace party_career
