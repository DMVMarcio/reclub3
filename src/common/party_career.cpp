#include "common/party_career.h"

#include <algorithm>
#include <span>

namespace party_career {

namespace {

using party::CareerProgress;
using party::kCapacity;

bool Here(const party::Room& room, unsigned slot) { return room.members[slot].presence != party::Presence::Empty; }

// where the race is among those the save has open, or -1
int Find(const CareerProgress& save, uint16_t race) {
    const std::span races(save.active_events.data(), std::min<size_t>(save.active_count, save.active_events.size()));
    const auto at = std::ranges::find(races, race);
    return at == races.end() ? -1 : int(at - races.begin());
}

std::span<const party::SyncCareerEvent> Details(const CareerProgress& save) {
    return {save.event_details.data(), std::min<size_t>(save.detail_count, save.event_details.size())};
}

}  // namespace

Answer CanStart(const party::Room& room, uint8_t city, uint16_t race) {
    if (city >= 4) return {};
    int line = -1;
    uint8_t least = 0xFF;  // how far along it one must be to have the race
    for (unsigned i = 0; i < kCapacity; i++) {
        if (!Here(room, i)) continue;
        const CareerProgress& save = room.career[i];
        if (!save.valid || !(save.unlocked_cities_mask >> city & 1)) return {false, uint8_t(i)};
        const int at = Find(save, race);
        if (at < 0 || save.active_lines[size_t(at)] >= party::kLines) continue;
        line = save.active_lines[size_t(at)];
        least = std::min(least, save.reached[city][size_t(line)]);
    }
    if (!race) return {true};
    if (line < 0) return {};
    for (unsigned i = 0; i < kCapacity; i++)
        if (Here(room, i) && Find(room.career[i], race) < 0 && room.career[i].reached[city][size_t(line)] < least)
            return {false, uint8_t(i)};
    return {true};
}

std::vector<Event> Events(const party::Room& room, uint8_t city) {
    std::vector<Event> out;
    for (unsigned n = 0; n < kCapacity; n++) {
        const unsigned i = (room.career_guide_slot + n) % kCapacity;
        if (!Here(room, i) || !room.career[i].valid) continue;
        for (const party::SyncCareerEvent& e : Details(room.career[i])) {
            if (e.city != city || std::ranges::find(out, e.race, &Event::race) != out.end() ||
                !CanStart(room, city, e.race).yes)
                continue;
            out.push_back({e, uint8_t(i)});
        }
    }
    return out;
}

}  // namespace party_career
