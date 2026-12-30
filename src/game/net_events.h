#pragma once
#include <cstdint>
#include <vector>

#include "common/party.h"
#include "xdk/hle.h"

// The races of the career that are open: those of the save here, told to the room, and those of the others' saves, lent
// to this one. A lent race stands among the save's own while the room plays, so that all of the game finds it there:
// its rival drives about, its sign stands on the start, and it is run as in the save that has it. It never reaches the
// file, nor what the career counts.
namespace net_events {

constexpr uint16_t kLent = 0xF000;  // the numbers they go by. A save counts its own up from 0
inline bool Lent(uint16_t event) { return event >= kLent; }

uint32_t Save();  // the career's, 0 without one
uint32_t CountRaces(uint32_t save);

struct Open {
    uint32_t at = 0;
    party::CareerEntry::Kind kind = party::CareerEntry::Race;
};
std::vector<Open> EachOpen(X86Context& ctx, uint32_t save);  // the save's own
uint16_t KeyAt(uint32_t at);                                 // party::RaceKey of a race or tournament
uint16_t EventOf(X86Context& ctx, uint32_t save, uint16_t race);
uint32_t At(X86Context& ctx, uint32_t save, uint16_t event);  // a race's place, 0 for none

uint16_t Borrow(X86Context& ctx, const party::CareerEntry& entry);  // the number it gets, 0 when it cannot be
void Undraw(X86Context& ctx, uint16_t event);  // the rivals' cars, of which a save has room for few
void GiveBack(X86Context& ctx);                // all of them

// The save without what is lent, for as long as it lives
class OwnAlone {
public:
    explicit OwnAlone(X86Context& ctx);
    ~OwnAlone();
    OwnAlone(const OwnAlone&) = delete;
    OwnAlone& operator=(const OwnAlone&) = delete;

private:
    X86Context& ctx_;
    std::vector<std::vector<uint8_t>> kept_;
    uint16_t underway_ = 0, picked_ = 0;
};

void Tell(X86Context& ctx, uint32_t save);  // what is open here, to the room
void Tick(X86Context& ctx, uint32_t stage, uint32_t screen);

// The rivals who drive about in the city as it was loaded, in the room's order
uint16_t Set();                      // another number for others, 0 when they are the save's own
uint16_t RaceOfSlot(uint32_t slot);  // party::RaceKey, 0 for none
uint32_t SlotOfRace(uint16_t race);  // as many as there are for none

}  // namespace net_events
