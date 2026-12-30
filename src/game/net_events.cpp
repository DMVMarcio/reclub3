#include "game/net_events.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <utility>

#include "common/net_words.h"
#include "common/party_career.h"
#include "core/log.h"
#include "game/city_parts.h"
#include "game/menus.h"
#include "game/net_career.h"
#include "game/net_menu.h"
#include "game/net_reload.h"
#include "game/net_rivals.h"
#include "game/net_session.h"
#include "game/wide_picture.h"

using namespace net_session;
using menus::ThisCall;
using party::CareerEntry;

namespace {

constexpr uint32_t kSave = 0xC;  // of the career manager
constexpr uint32_t kRacesFrom = 0xA5C, kRacesTo = 0xA60, kRaceSize = 0x4C;
constexpr uint32_t kTournamentsFrom = 0xA6C, kTournamentsTo = 0xA70, kTournamentSize = 0x50, kTournamentState = 0x4C;
constexpr uint32_t kSaveLevel = 0xAC9;  // uint8
constexpr uint32_t kPicked = 0xA8C;     // int16: a race by its place in the list, or -1
constexpr uint32_t kUnderway = 0x58;    // uint16: the event that was started, 0 for none
constexpr uint32_t kRaces = 0xA58;      // the list itself
constexpr uint32_t kPush = 0x282630;    // thiscall(race) on it
constexpr uint32_t kErase = 0x280DA0;   // thiscall(where it writes what comes next, race) on it
constexpr uint32_t kUndraw = 0x27D240;  // thiscall(save) on a race: gives the places of its rivals' cars back
constexpr uint32_t kFindRace = 0x27EFF0, kFindEvent = 0x2808A0;  // thiscall(event): its index or -1, and its place or 0

// of a race: uint16 its number, int16 its place in the city's list, int8 the city, the rival, the club
constexpr uint32_t kId = 4, kRace = 6, kCityOf = 8, kRival = 9, kClub = 0xA;
constexpr uint32_t kRoute = 0x1C, kLevel = 0x25, kRivals = 0x26, kDrawn = 0x27, kDrawnCars = 0x34;
constexpr uint32_t kFloats[] = {0xC, 0x10, 0x14, 0x18, 0x28, 0x2C, 0x30};
constexpr uint32_t kRaceClass = 0x473E74;
constexpr uint32_t kMostRivals = 7, kMostLevel = 200;

constexpr uint32_t kCityList = 0x557EE4, kCityListSize = 0x50, kRaceCount = 0x14;  // of a city: how many races
constexpr uint32_t kLeads = 0x44, kLeadCount = 0x48;  // of it: uint8 a race, uint8 the way its rival leads there
constexpr uint32_t kFlags = 0x24, kLeadsThere = 1;    // of a race

constexpr uint32_t kCitySave = 0x1320, kSlots = 0x12D8, kSlotSize = 12, kSlotCount = 0x12FC;
constexpr uint32_t kFollowed = 0x1258, kMetThere = 0x125C;  // int32: the rival who drives ahead, or -1

constexpr double kSettled = 2;  // seconds that a list stays as it is before the city is loaded for it

uint16_t g_next = net_events::kLent;
std::vector<uint16_t> g_slots;   // the race of each rival of the city
std::vector<uint16_t> g_wanted;  // of each that the room asked for as it loaded
bool g_making = false;           // the room's rivals have been made: none of the save's own
bool g_shared = false;           // the city has the room's
uint32_t g_revision = 0;         // of the list that the races lent are of
uint32_t g_watched = 0;
double g_since = 0, g_looked = 0;

uint32_t Races(uint32_t save) { return R32(save + kRacesFrom); }
uint32_t RacesEnd(uint32_t save) { return R32(save + kRacesTo); }

// A race on the game's stack for as long as it lives
class GuestRace {
public:
    GuestRace(X86Context& ctx, const void* bytes) : ctx_(ctx), esp_(ctx.esp) {
        ctx.esp -= kRaceSize;
        std::memcpy(HostPtr(ctx.esp), bytes, kRaceSize);
        address_ = ctx.esp;
    }
    ~GuestRace() { ctx_.esp = esp_; }
    GuestRace(const GuestRace&) = delete;
    GuestRace& operator=(const GuestRace&) = delete;
    uint32_t Address() const { return address_; }

private:
    X86Context& ctx_;
    uint32_t esp_, address_;
};

void Erase(X86Context& ctx, uint32_t save, uint32_t at) {
    const uint32_t esp = ctx.esp;
    ctx.esp -= 4;
    ThisCall(ctx, kErase, save + kRaces, {ctx.esp, at});
    ctx.esp = esp;
}

uint32_t FirstLent(uint32_t save) {
    for (uint32_t at = Races(save); city_parts::Filled(at) && at + kRaceSize <= RacesEnd(save); at += kRaceSize)
        if (net_events::Lent(G<uint16_t>(at + kId))) return at;
    return 0;
}

uint16_t PickedEvent(uint32_t save) {
    const int index = G<int16_t>(save + kPicked);
    const uint32_t at = Races(save) + uint32_t(index) * kRaceSize;
    return index >= 0 && at + kRaceSize <= RacesEnd(save) ? G<uint16_t>(at + kId) : uint16_t(0);
}
void Pick(X86Context& ctx, uint32_t save, uint16_t event) {
    G<int16_t>(save + kPicked) = event ? int16_t(ThisCall(ctx, kFindRace, save, {event})) : int16_t(-1);
}

bool HasLead(uint32_t city, int race) {
    const uint32_t from = R32(city + kLeads);
    for (uint32_t i = 0; city_parts::Filled(from) && i < std::min(R32(city + kLeadCount), 256u); i++)
        if (G<uint8_t>(from + i * 2) == race) return true;
    return false;
}

// What comes from another computer goes into lists of this one
bool Sound(const std::array<uint8_t, kRaceSize>& race) {
    const auto byte = [&](uint32_t at) { return int(int8_t(race[at])); };
    const auto word = [&](uint32_t at) { return int(int16_t(race[at] | race[at + 1] << 8)); };
    const int city = byte(kCityOf);
    if (city < 0 || city >= 4) return false;
    const uint32_t there = R32(kCityList) + uint32_t(city) * kCityListSize;
    const int races = int(R32(there + kRaceCount));
    if (race[kFlags] & kLeadsThere && !HasLead(there, word(kRace))) return false;
    for (const uint32_t at : kFloats) {
        float value;
        std::memcpy(&value, race.data() + at, sizeof(value));
        if (!std::isfinite(value)) return false;
    }
    return word(kRace) >= 0 && word(kRace) < races && word(kRoute) >= -1 && word(kRoute) < races &&
           byte(kRival) >= -1 && byte(kRival) < int(party::kCityRivals) && byte(kClub) >= -1 &&
           byte(kClub) < int(party::kClubs) && race[kRivals] <= kMostRivals &&
           (race[kLevel] <= kMostLevel || race[kLevel] == 0xFF);
}

// also while it loads, when the config does not say that it is a network game
bool RoomCity() {
    return party::Active() && (Online() || net_menu::IsLoadingNetworkSession()) && OpenCity() &&
           net_menu::CareerWanted() && City() < 4;
}

party::SharedCareer::City Wanted(uint8_t city) { return party::Shared().cities[city]; }

std::vector<uint16_t> RivalRaces(const party::SharedCareer::City& city) {
    std::vector<uint16_t> out;
    for (uint32_t i = 0; i < city.rivals; i++) out.push_back(city.list[i].race);
    return out;
}

// Those of the list that the save here does not have
void BorrowAll(X86Context& ctx, uint32_t save, const party::SharedCareer::City& city) {
    for (uint32_t i = 0; i < city.count; i++)
        if (!net_events::EventOf(ctx, save, city.list[i].race)) net_events::Borrow(ctx, city.list[i]);
}

}  // namespace

namespace net_events {

uint32_t Save() {
    const uint32_t manager = R32(kCareerMgr);
    return manager ? R32(manager + kSave) : 0;
}

uint32_t CountRaces(uint32_t save) { return (RacesEnd(save) - Races(save)) / kRaceSize; }

uint16_t KeyAt(uint32_t at) {
    return city_parts::Filled(at) ? party::RaceKey(G<uint8_t>(at + kCityOf), G<int16_t>(at + kRace)) : uint16_t(0);
}

std::vector<Open> EachOpen(X86Context& ctx, uint32_t save) {
    std::vector<Open> out;
    const uint32_t race = Races(save), races_end = RacesEnd(save);
    for (uint32_t at = race; city_parts::Filled(race) && at + kRaceSize <= races_end && at < race + 64 * kRaceSize;
         at += kRaceSize)
        if (!Lent(G<uint16_t>(at + kId))) out.push_back({at, CareerEntry::Race});
    const uint32_t first = R32(save + kTournamentsFrom), last = R32(save + kTournamentsTo);
    for (uint32_t i = 0; city_parts::Filled(first) && first + (i + 1) * kTournamentSize <= last && i < 32; i++)
        if (const uint32_t at = first + i * kTournamentSize; G<uint8_t>(at + kTournamentState) == 2)  // and not won
            out.push_back({at, CareerEntry::Tournament});
    // those of a series are hidden among the tournaments
    for (const uint16_t event : net_rivals::SeriesRaces())
        if (const uint32_t at = At(ctx, save, event)) out.push_back({at, CareerEntry::Series});
    return out;
}

uint32_t At(X86Context& ctx, uint32_t save, uint16_t event) {
    const uint32_t at = event ? ThisCall(ctx, kFindEvent, save, {event}) : 0;
    return city_parts::Filled(at) ? at : 0;
}

uint16_t EventOf(X86Context& ctx, uint32_t save, uint16_t race) {
    for (const Open& open : EachOpen(ctx, save))
        if (KeyAt(open.at) == race) return G<uint16_t>(open.at + kId);
    return 0;
}

uint16_t Borrow(X86Context& ctx, const CareerEntry& entry) {
    const uint32_t save = Save();
    if (!save || !entry.race) return 0;
    for (uint32_t at = Races(save); city_parts::Filled(at) && at + kRaceSize <= RacesEnd(save); at += kRaceSize)
        if (Lent(G<uint16_t>(at + kId)) && KeyAt(at) == entry.race) return G<uint16_t>(at + kId);
    std::array<uint8_t, kRaceSize> race{};
    std::memcpy(race.data() + 4, entry.data.data(), entry.data.size());
    if (!Sound(race) || party::RaceKey(race[kCityOf], int16_t(race[kRace] | race[kRace + 1] << 8)) != entry.race)
        return 0;
    if (++g_next == 0) g_next = kLent + 1;
    std::memcpy(race.data(), &kRaceClass, 4);
    std::memcpy(race.data() + kId, &g_next, 2);
    // the cars that its owner's save has drawn mean nothing here
    race[kDrawn] = 0;
    std::fill(race.begin() + kDrawnCars, race.end(), uint8_t(0xFF));
    const GuestRace at(ctx, race.data());
    ThisCall(ctx, kPush, save + kRaces, {at.Address()});
    LOGI("net_events: race %d of city %u borrowed as %u", party::RaceIndex(entry.race), unsigned(race[kCityOf]),
         unsigned(g_next));
    return g_next;
}

void Undraw(X86Context& ctx, uint16_t event) {
    const uint32_t save = Save(), at = save ? At(ctx, save, event) : 0;
    if (at) ThisCall(ctx, kUndraw, at, {save});
}

void GiveBack(X86Context& ctx) {
    const uint32_t save = Save();
    if (!save || !FirstLent(save)) return;
    const uint16_t picked = PickedEvent(save);
    while (const uint32_t at = FirstLent(save)) {
        ThisCall(ctx, kUndraw, at, {save});
        Erase(ctx, save, at);
    }
    Pick(ctx, save, Lent(picked) ? uint16_t(0) : picked);
    if (Lent(G<uint16_t>(save + kUnderway))) G<uint16_t>(save + kUnderway) = 0;
}

OwnAlone::OwnAlone(X86Context& ctx) : ctx_(ctx) {
    const uint32_t save = Save();
    if (!save || !FirstLent(save)) return;
    picked_ = PickedEvent(save);
    while (const uint32_t at = FirstLent(save)) {
        const auto* bytes = static_cast<const uint8_t*>(HostPtr(at));
        kept_.emplace_back(bytes, bytes + kRaceSize);
        Erase(ctx, save, at);
    }
    Pick(ctx, save, Lent(picked_) ? uint16_t(0) : picked_);
    if (Lent(G<uint16_t>(save + kUnderway))) underway_ = std::exchange(G<uint16_t>(save + kUnderway), uint16_t(0));
}

OwnAlone::~OwnAlone() {
    const uint32_t save = Save();
    if (!save || kept_.empty()) return;
    for (const std::vector<uint8_t>& race : kept_) {
        const GuestRace at(ctx_, race.data());
        ThisCall(ctx_, kPush, save + kRaces, {at.Address()});
    }
    if (Lent(picked_)) Pick(ctx_, save, picked_);
    if (underway_ && !G<uint16_t>(save + kUnderway)) G<uint16_t>(save + kUnderway) = underway_;
}

void Tell(X86Context& ctx, uint32_t save) {
    party::CareerEntries out;
    out.level = G<uint8_t>(save + kSaveLevel);
    for (const Open& open : EachOpen(ctx, save)) {
        const uint16_t race = KeyAt(open.at);
        const auto end = out.list.begin() + out.count;
        if (!race || end == out.list.end() || std::ranges::find(out.list.begin(), end, race, &CareerEntry::race) != end)
            continue;
        CareerEntry& entry = out.list[out.count++];
        entry.race = race;
        entry.kind = open.kind;
        std::memcpy(entry.data.data(), HostPtr(open.at + 4), entry.data.size());
        // what differs from one moment to the next, or says nothing elsewhere
        std::fill(entry.data.begin() + (kDrawnCars - 4), entry.data.end(), uint8_t(0xFF));
        entry.data[kId - 4] = entry.data[kId - 3] = entry.data[kDrawn - 4] = 0;
    }
    // the save changes their order as they come up
    std::ranges::sort(out.list.begin(), out.list.begin() + out.count, {}, &CareerEntry::race);
    party::UpdateLocalCareerEntries(out);
}

uint16_t Set() {
    if (!g_shared) return 0;
    uint32_t hash = 2166136261u;
    for (const uint16_t race : g_slots) hash = (hash ^ race) * 16777619u;
    return uint16_t(hash >> 16 ^ hash) | 1;
}

uint16_t RaceOfSlot(uint32_t slot) { return slot < g_slots.size() ? g_slots[slot] : uint16_t(0); }

uint32_t SlotOfRace(uint16_t race) { return uint32_t(std::ranges::find(g_slots, race) - g_slots.begin()); }

void Tick(X86Context& ctx, uint32_t stage, uint32_t screen) {
    if (!Online() && !party::Active()) {
        if (const uint32_t save = Save(); save && FirstLent(save)) GiveBack(ctx);
        g_revision = g_watched = 0;
        return;
    }
    const double now = net_motion::Now();
    if (party::Now().state == party::State::Hosting && now - g_looked > 0.5) {
        g_looked = now;
        party::SetShared(party_career::Shared(party::Snapshot(), party::Entries()));
    }
    const uint32_t revision = party::SharedRevision(), save = Save();
    if (g_watched != revision) {
        g_watched = revision;
        g_since = now;
    }
    if (g_revision == revision || now - g_since < kSettled || !save || !RoomCity() || stage != kCityStage || screen ||
        wide_picture::Loading() || net_reload::Underway() || !party::Now().In() || !LocalPlayer())
        return;
    const party::Room room = party::Snapshot();
    if (room.lead.phase == party::Lead::Leading || room.lead.phase == party::Lead::Arrived || room.proposal.Voting())
        return;  // they are on their way to a race
    g_revision = revision;
    const party::SharedCareer::City wanted = Wanted(City());
    if (RivalRaces(wanted) != g_wanted) {
        LOGR("net_events: other rivals in city %u", unsigned(City()));
        party::PostNotice(net_words::Get(net_words::NewRivals), net_words::Get(net_words::NewRivalsText));
        net_reload::Now(ctx);
    } else {
        BorrowAll(ctx, save, wanted);  // the signs of races are put up as they are found in the list
    }
}

}  // namespace net_events

// The career writes itself into the file: thiscall(file)
X86_EXTERN_FUNC(__imp__sub_0027F740);
X86_FUNC(sub_0027F740) {
    const net_events::OwnAlone own(ctx);
    __imp__sub_0027F740(ctx, base);
}

// The rivals who drive about the career's city, as it loads: thiscall(). Each save has its own, and takes them in the
// order that it has drawn them
X86_EXTERN_FUNC(__imp__sub_001D9720);
X86_EXTERN_FUNC(__imp__sub_001D8C90);
X86_FUNC(sub_001D9720) {
    const uint32_t city = ctx.ecx, save = net_events::Save();
    g_slots.clear();
    g_wanted.clear();
    g_shared = RoomCity() && save && party::SharedRevision();
    if (!g_shared) return __imp__sub_001D9720(ctx, base);
    g_revision = party::SharedRevision();
    const party::SharedCareer::City wanted = Wanted(City());
    g_wanted = RivalRaces(wanted);
    BorrowAll(ctx, save, wanted);
    for (uint32_t i = 0; i < wanted.rivals; i++) {
        const uint16_t race = wanted.list[i].race;
        uint16_t event = net_events::EventOf(ctx, save, race);
        if (!event) event = net_events::Borrow(ctx, wanted.list[i]);
        const uint32_t at = net_events::At(ctx, save, event), made = R32(city + kSlotCount);
        if (at) ThisCall(ctx, 0x1D8C90, city, {at});
        if (R32(city + kSlotCount) != made) g_slots.push_back(race);
    }
    LOGR("net_events: %zu of the room's %u rivals in city %u, %u races", g_slots.size(), wanted.rivals,
         unsigned(City()), wanted.count);
    g_making = true;
    ctx.ecx = city;
    __imp__sub_001D9720(ctx, base);
    g_making = false;
}
X86_FUNC(sub_001D8C90) {
    if (g_making) return Return(ctx, 0, 1);
    __imp__sub_001D8C90(ctx, base);
}

// Which car such a rival drives and how good it is: thiscall(rival, config), by the level of the save
X86_EXTERN_FUNC(__imp__sub_001D7890);
X86_FUNC(sub_001D7890) {
    const uint32_t save = net_events::Save();
    if (!g_shared || !save) return __imp__sub_001D7890(ctx, base);
    const uint8_t own = std::exchange(G<uint8_t>(save + kSaveLevel), uint8_t(party::Shared().level));
    __imp__sub_001D7890(ctx, base);
    G<uint8_t>(save + kSaveLevel) = own;
}

// Which of them are to be seen: thiscall(). A save brings out its tournaments' rivals after a while, each its own; the
// room has them all from the start, but for when one is followed
X86_EXTERN_FUNC(__imp__sub_001D86A0);
X86_FUNC(sub_001D86A0) {
    const uint32_t city = ctx.ecx;
    __imp__sub_001D86A0(ctx, base);
    if (!g_shared || int32_t(R32(city + kFollowed)) >= 0 || int32_t(R32(city + kMetThere)) >= 0) return;
    for (uint32_t i = 0; i < g_slots.size(); i++) net_session::ShowRival(i);
}
