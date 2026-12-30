#include "common/party_career.h"

#include <algorithm>
#include <span>

namespace party_career {

namespace {

using party::CareerProgress;
using party::kCapacity;

bool Here(const party::Room& room, unsigned slot) { return room.members[slot].presence != party::Presence::Empty; }

bool Open(const CareerProgress& save, uint16_t event) {
    const std::span events(save.active_events.data(), std::min<size_t>(save.active_count, save.active_events.size()));
    return std::ranges::find(events, event) != events.end();
}

std::span<const party::SyncCareerEvent> Details(const CareerProgress& save) {
    return {save.event_details.data(), std::min<size_t>(save.detail_count, save.event_details.size())};
}

}  // namespace

Answer CanStart(const party::Room& room, uint8_t city, uint16_t event) {
    if (city >= 4) return {};
    bool open = false;
    uint16_t least = 0xFFFF;
    for (unsigned i = 0; i < kCapacity; i++) {
        if (!Here(room, i)) continue;
        const CareerProgress& save = room.career[i];
        if (!save.valid || !(save.unlocked_cities_mask >> city & 1)) return {false, uint8_t(i)};
        if (!Open(save, event)) continue;
        open = true;
        least = std::min(least, save.completed_count);
    }
    if (!event) return {true};
    if (!open) return {};
    for (unsigned i = 0; i < kCapacity; i++)
        if (Here(room, i) && !Open(room.career[i], event) && room.career[i].completed_count <= least)
            return {false, uint8_t(i)};
    return {true};
}

std::vector<Event> Events(const party::Room& room, uint8_t city) {
    std::vector<Event> out;
    for (unsigned n = 0; n < kCapacity; n++) {
        const unsigned i = (room.career_guide_slot + n) % kCapacity;
        if (!Here(room, i) || !room.career[i].valid) continue;
        for (const party::SyncCareerEvent& e : Details(room.career[i])) {
            if (e.city != city || std::ranges::find(out, e.event_id, &Event::event_id) != out.end() ||
                !CanStart(room, city, e.event_id).yes)
                continue;
            out.push_back({e, uint8_t(i)});
        }
    }
    return out;
}

int16_t RaceIndex(const party::Room& room, uint16_t event) {
    for (unsigned i = 0; i < kCapacity; i++) {
        if (!Here(room, i)) continue;
        for (const party::SyncCareerEvent& e : Details(room.career[i]))
            if (e.event_id == event && e.race_idx >= 0) return e.race_idx;
    }
    return -1;
}

}  // namespace party_career
