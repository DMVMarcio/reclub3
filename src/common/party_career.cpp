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
    if (line >= int(party::kRivalLine) && line < int(party::kRivalLine + party::kCityRivals)) return {true};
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

party::SharedCareer Shared(const party::Room& room, const std::array<party::CareerEntries, party::kCapacity>& saves) {
    party::SharedCareer out;
    out.level = saves[room.career_guide_slot % kCapacity].level;
    // those of who is least far on first: nobody else's could be started by all of them
    const auto each = [&](uint8_t city, auto take) {
        for (unsigned n = 0; n < kCapacity; n++) {
            const unsigned who = (room.career_guide_slot + n) % kCapacity;
            for (uint32_t i = 0; Here(room, who) && i < std::min(saves[who].count, uint32_t(party::kMaxEntries)); i++) {
                const party::CareerEntry& entry = saves[who].list[i];
                if (entry.race && entry.kind != party::CareerEntry::Series && party::RaceCity(entry.race) == city &&
                    CanStart(room, city, entry.race).yes)
                    take(entry);
            }
        }
    };
    for (uint8_t city = 0; city < 4; city++) {
        party::SharedCareer::City& to = out.cities[city];
        const auto listed = [&](auto same) { return std::any_of(to.list.begin(), to.list.begin() + to.count, same); };
        each(city, [&](const party::CareerEntry& entry) {
            if (entry.Rival() < 0 || entry.Route() < 0 || to.count == party::kMaxCityRivals ||
                listed([&](const party::CareerEntry& other) { return other.Rival() == entry.Rival(); }))
                return;
            to.list[to.count++] = entry;
        });
        to.rivals = to.count;
        each(city, [&](const party::CareerEntry& entry) {
            if (entry.Rival() >= 0 || entry.kind != party::CareerEntry::Race || to.count == to.list.size() ||
                listed([&](const party::CareerEntry& other) { return other.race == entry.race; }))
                return;
            for (unsigned i = 0; i < kCapacity; i++)
                if (Here(room, i) && Find(room.career[i], entry.race) < 0) {
                    to.list[to.count++] = entry;
                    return;
                }
        });
    }
    return out;
}

}  // namespace party_career
