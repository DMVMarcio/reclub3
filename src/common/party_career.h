#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "common/party.h"

// Which races of the career a room can start together, from what each member's save has open.
namespace party_career {

// Everyone's save has the city, and at least one has the race open now. The others have it too, or are as far along its
// line: they have run it before or drew other races there, and help. Nobody is taken to a race still ahead of them, but
// for a rival's: he stands beside the story, and whoever he shows up for has him show up for all.
struct Answer {
    bool yes = false;
    uint8_t held_by = party::kNoSlot;  // whose save is in the way
};
Answer CanStart(const party::Room& room, uint8_t city, uint16_t race);

struct Event : party::SyncCareerEvent {
    uint8_t owner = 0;  // a member whose race it is
    bool Tournament() const { return flags & 1; }
    bool Rival() const { return flags & 2; }
};

// What each city shows to all of them alike, out of every save (the host's work)
party::SharedCareer Shared(const party::Room& room, const std::array<party::CareerEntries, party::kCapacity>& saves);

std::vector<Event> Events(const party::Room& room, uint8_t city);  // those it can start, of who is least far on first
}  // namespace party_career
