// The rivals of the career who drive about the city or stand in it take a challenge by themselves when they are flashed
// at: one drives ahead to the start, another begins the race on the spot. In a room they first look whether everybody's
// save has come that far, and a race on the spot is put to the vote as any other.
#include "game/net_rivals.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <string>

#include "common/party.h"
#include "core/log.h"
#include "game/city_parts.h"
#include "game/menus.h"
#include "game/net_career.h"
#include "game/net_first_player.h"
#include "game/net_session.h"

using namespace net_session;
using menus::ThisCall;

namespace {

constexpr uint32_t kRivalManager = 0x534074, kRivalSize = 0x43C, kDriver = 0x5C;  // +0 how many, +8 the first
constexpr uint32_t kRace = 0x533E24, kSlotEvents = 0x12E0;  // [+4]: the city, with 12 bytes for each rival it shows

constexpr uint32_t kDriverState = 0x1C0;     // of a driver: 0 until it is challenged
constexpr uint32_t kDriverPlace = 0x1E9340;  // thiscall(): its place
constexpr uint32_t kReach = 0x4B2ABC;        // float: metres from which the lights are seen
constexpr uint32_t kFlashArmed = 0x5341A0;   // uint8: the lights have been off since the last time they were taken

constexpr uint32_t kCar = 0x14, kCarModel = 0xC, kFlashing = 0x132;  // of a player: uint8 of its car's model

// One who stands in the city: a step of the career, with his races and movies in turn, 8 bytes each
constexpr uint32_t kSteps = 0x10, kStepsFrom = 0x78, kStepsTo = 0x7C, kStepSize = 12;  // [[kCareerMgr]+0xC]+0x10
constexpr uint32_t kHisKind = 0x470348;                                                // the class
constexpr uint32_t kActive = 0xC, kSpot = 0x18, kRivalCount = 0x44, kBegun = 0xE0, kAt = 0xDC;
constexpr uint32_t kSeen = 0xE1;  // uint8: the player was here with the lights off
constexpr uint32_t kListCount = 0x10, kListItems = 0x14, kItemSize = 8, kIsMovie = 4, kItemEvent = 6;
constexpr uint32_t kStandings = 0x48, kStandingSize = 12, kStandingCount = 0x45;  // [+0x48]: of each rival, +4 points
constexpr uint32_t kCounted = 8;                                                  // of a standing: for this race
constexpr uint32_t kPrizePoints = 0x4C;                                           // int32 for each place
constexpr uint32_t kPoints = 0xD8, kOwnCounted = 0xD5;                            // the player's
constexpr uint32_t kDrawHis = 0x2633A0;  // thiscall(): his cars and those of his friends for the race

constexpr uint32_t kIsNear = 0x1CBC00;  // thiscall(place, height, reach, other place, 0, 0, 0) on the city
constexpr uint32_t kCityReach = 0x1324, kSpotPlace = 0x24, kSpotHeight = 0x30, kMatrixPlace = 0x24;

constexpr uint32_t kSetRivalCars = 0x26B110;                     // thiscall(car) on a config
constexpr uint32_t kClearLook = 0x26B1B0, kSetGiven = 0x26B210;  // thiscall(slot, 0) on it
constexpr uint32_t kDrawArcade = 0x28DEB0, kCarLists = 0x10;     // thiscall(config, rivals, of the given car)
constexpr uint32_t kDrawer = 0x18, kGivenCar = 0x120;            // on [[kCareerMgr]+kCarLists]+kDrawer

// How fast a car is among all of them, 0 to 200: what rivals are drawn by
constexpr uint32_t kLevels = 0x24, kLevelOf = 0x28CC30;  // thiscall(car config) on [[kCareerMgr]+kCarLists]+kLevels
constexpr uint32_t kModelOf = 0x270AE0;                  // thiscall() on a car config: below 0 for none
constexpr uint32_t kSaveLevel = 0xAC9;                   // uint8 of the save's career, for races without their own
constexpr int kArcadeMore = 15;                          // what the arcade's rivals are above the player

// a race of the save: uint8 its level, whether its rivals are drawn
constexpr uint32_t kEntrySize = 0x4C, kEntryLevel = 0x25, kEntryDrawn = 0x27;
constexpr uint32_t kDrawEntry = 0x2774B0;      // thiscall() on the career: of the race under way, unless drawn
constexpr uint32_t kEntryToConfig = 0x28D580;  // thiscall(entry, config) on the drawer

// while rivals are drawn for the room: what the player's car, which they are measured by, counts as
int g_level = -1;
uint32_t g_measure = 0;

uint32_t FlashOf(uint32_t player) {
    const uint32_t car = player ? R32(player + kCar) : 0, model = car ? R32(car + kCarModel) : 0;
    return city_parts::Filled(model) ? model + kFlashing : 0;
}

uint32_t TheCity() {
    const uint32_t race = R32(kRace);
    return race ? R32(race + 4) : 0;
}

uint16_t EventOf(uint32_t driver) {
    const uint32_t manager = R32(kRivalManager), first = manager ? R32(manager + 8) : 0, city = TheCity();
    for (uint32_t i = 0; first && city && i < R32(manager) && i < 8; i++)
        if (R32(first + i * kRivalSize + kDriver) == driver) return G<uint16_t>(city + kSlotEvents + i * 12);
    return 0;
}

uint32_t Item(uint32_t him, uint32_t index) { return R32(him + kListItems) + index * kItemSize; }

// the race that he offers now: his first, or the one that the series has come to
uint32_t NextRace(uint32_t him) {
    const uint32_t count = std::min(R32(him + kListCount), 32u);
    uint32_t at = G<uint8_t>(him + kBegun) ? R32(him + kAt) : 0;
    while (at < count && G<uint8_t>(Item(him, at) + kIsMovie)) at++;
    return at < count ? at : 0xFFFFFFFF;
}
uint16_t NextEvent(uint32_t him) {
    const uint32_t at = NextRace(him);
    return at == 0xFFFFFFFF ? uint16_t(0) : G<uint16_t>(Item(him, at) + kItemEvent);
}

template <class Wanted>
uint32_t FindHim(Wanted wanted) {
    const uint32_t manager = R32(kCareerMgr), save = manager ? R32(manager + 0xC) : 0;
    const uint32_t steps = save ? R32(save + kSteps) : 0;
    if (!steps) return 0;
    const uint32_t from = R32(steps + kStepsFrom), to = R32(steps + kStepsTo);
    for (uint32_t at = from; city_parts::Filled(from) && at < to && at < from + 256 * kStepSize; at += kStepSize) {
        const uint32_t him = R32(at + 8);
        if (city_parts::Filled(him) && R32(him) == kHisKind && G<uint8_t>(him + kActive) && wanted(him)) return him;
    }
    return 0;
}

// While it lives nobody seems to flash
class LightsOff {
public:
    explicit LightsOff(uint32_t flash) : flash_(flash), was_(flash ? G<uint8_t>(flash) : uint8_t(0)) {
        if (flash_) G<uint8_t>(flash_) = 0;
    }
    ~LightsOff() {
        if (flash_) G<uint8_t>(flash_) = was_;
    }
    LightsOff(const LightsOff&) = delete;
    LightsOff& operator=(const LightsOff&) = delete;
    bool Were() const { return was_; }

private:
    uint32_t flash_;
    uint8_t was_;
};

// While it lives the player's car counts as one of that level
class Level {
public:
    Level(int level, uint32_t config) {
        g_level = level;
        g_measure = R32(config + kGivenCar);
    }
    ~Level() { g_level = -1; }
    Level(const Level&) = delete;
    Level& operator=(const Level&) = delete;
};

}  // namespace

namespace net_rivals {

void TellLevel(X86Context& ctx) {
    static double looked = 0;
    const double now = net_motion::Now();
    if (now - looked < 1) return;
    looked = now;
    const uint32_t manager = R32(kCareerMgr), lists = manager ? R32(manager + kCarLists) : 0;
    const uint32_t levels = lists ? R32(lists + kLevels) : 0, config = R32(kGameConfig);
    const uint32_t car = config ? R32(config + kCars + LocalSlot() * kCarStride) : 0;
    const bool known = levels && city_parts::Filled(car) && int32_t(ThisCall(ctx, kModelOf, car, {})) >= 0;
    party::UpdateLocalCar(known ? uint8_t(std::min(ThisCall(ctx, kLevelOf, levels, {car}), 200u)) : party::kNoLevel);
}

int RoomLevel() {
    if (party::g_rival_level == party::kHostsCar || !party::Active()) return -1;
    const party::Room room = party::Snapshot();
    int count = 0, sum = 0, least = 0xFF;
    for (const party::Member& member : room.members) {
        if (member.presence == party::Presence::Empty || member.car_level == party::kNoLevel) continue;
        count++, sum += member.car_level, least = std::min(least, int(member.car_level));
    }
    if (count < 2) return -1;
    return party::g_rival_level == party::kSlowestCar ? least : sum / count;
}

void Draw(X86Context& ctx, uint32_t config, uint32_t count, int32_t car) {
    const uint32_t manager = R32(kCareerMgr), lists = manager ? R32(manager + kCarLists) : 0;
    const uint32_t drawer = lists ? R32(lists + kDrawer) : 0;
    if (!config || !drawer || !count || !city_parts::Filled(R32(config + kGivenCar))) return;
    count = std::min(count, kMost);  // a config may ask for 100, as many as the race has
    const int room = RoomLevel();
    const Level level(room < 0 ? -1 : std::max(room - kArcadeMore, 0), config);
    if (room >= 0) LOGR("net_rivals: %u rivals of level %d, that of the room", count, room);
    ThisCall(ctx, kSetRivalCars, config, {uint32_t(car)});
    for (uint32_t i = 0; i < kSlots; i++) {
        ThisCall(ctx, kSetGiven, config, {i, 0});
        ThisCall(ctx, kClearLook, config, {i, 0});
    }
    // The more players, the fewer models the console's memory had room for: with four of them, one for all rivals
    const uint32_t current = R32(kGameConfig), players = R32(current + kMaxPlayers), rules = R32(kGameRules);
    W32(current + kMaxPlayers, 1);
    W32(kGameRules, 1);
    ThisCall(ctx, kDrawArcade, drawer, {config, count, car < 0 ? 0 : count});
    W32(kGameRules, rules);
    W32(current + kMaxPlayers, players);
}

void Balance(X86Context& ctx, uint32_t config, uint32_t entry) {
    const uint32_t manager = R32(kCareerMgr), lists = manager ? R32(manager + kCarLists) : 0;
    const uint32_t drawer = lists ? R32(lists + kDrawer) : 0;
    const int level = drawer ? RoomLevel() : -1;
    if (level < 0 || G<uint8_t>(entry + kEntryLevel) == level) return;
    LOGR("net_rivals: rivals of level %d, not %u", level, unsigned(G<uint8_t>(entry + kEntryLevel)));
    std::array<uint8_t, kEntrySize> kept;
    std::memcpy(kept.data(), HostPtr(entry), kept.size());
    G<uint8_t>(entry + kEntryLevel) = uint8_t(level);
    G<uint8_t>(entry + kEntryDrawn) = 0;
    ThisCall(ctx, kDrawEntry, manager, {});
    ThisCall(ctx, kEntryToConfig, drawer, {entry, config});
    std::memcpy(HostPtr(entry), kept.data(), kept.size());
}

std::vector<uint16_t> SeriesRaces() {
    std::vector<uint16_t> out;
    FindHim([&](uint32_t him) {
        if (const uint16_t event = NextEvent(him)) out.push_back(event);
        return false;
    });
    return out;
}

bool PrepareSeries(X86Context& ctx, uint32_t next, uint16_t event) {
    const uint32_t him = FindHim([&](uint32_t one) { return NextEvent(one) == event; });
    if (!him) return false;
    if (!G<uint8_t>(him + kBegun)) {
        const uint32_t save = R32(R32(kCareerMgr) + 0xC);
        const uint8_t own = G<uint8_t>(save + kSaveLevel);
        const int room = RoomLevel();
        if (room >= 0) G<uint8_t>(save + kSaveLevel) = uint8_t(room);
        {
            const Level level(room, R32(kGameConfig));
            ThisCall(ctx, kDrawHis, him, {});
        }
        G<uint8_t>(save + kSaveLevel) = own;
        const uint32_t first = NextRace(him);
        G<uint8_t>(him + kBegun) = 1;
        W32(him + kAt, first);  // past what he says before it
    }
    W32(next + kRivals, G<uint8_t>(him + kRivalCount));
    LOGI("net_rivals: race %u is number %u of a series", unsigned(event), R32(him + kAt));
    return true;
}

// The game goes by the place of the first player. Here the room has won, whoever of it came first: the player gets the
// first place's points, and the rivals the places after it
bool SeriesWon(uint16_t event) {
    // the result has gone on to the next of the list already
    const uint32_t him = FindHim([&](uint32_t one) {
        const uint32_t at = R32(one + kAt);
        return G<uint8_t>(one + kBegun) && at && at <= R32(one + kListCount) &&
               !G<uint8_t>(Item(one, at - 1) + kIsMovie) && G<uint16_t>(Item(one, at - 1) + kItemEvent) == event;
    });
    if (!him || !TheCity()) return false;
    G<int32_t>(him + kPoints) += G<int32_t>(him + kPrizePoints);
    G<uint8_t>(him + kOwnCounted) = 1;
    const uint32_t standings = R32(him + kStandings);
    for (uint32_t i = 0; city_parts::Filled(standings) && i < G<uint8_t>(him + kStandingCount) && i < 7; i++) {
        const uint32_t one = standings + i * kStandingSize;
        G<int32_t>(one + 4) += G<int32_t>(him + kPrizePoints + (i + 1) * 4);
        G<uint8_t>(one + kCounted) = 1;
    }
    return true;
}

bool InSeries() {
    return FindHim([](uint32_t him) { return G<uint8_t>(him + kBegun) != 0; }) != 0;
}

}  // namespace net_rivals

// The level of a car: thiscall(car config)
X86_EXTERN_FUNC(__imp__sub_0028CC30);
X86_FUNC(sub_0028CC30) {
    if (g_level >= 0 && R32(ctx.esp + 4) == g_measure) return Return(ctx, uint32_t(g_level), 1);
    __imp__sub_0028CC30(ctx, base);
}

// One who drives about, each frame: thiscall()
X86_EXTERN_FUNC(__imp__sub_001E5570);
X86_FUNC(sub_001E5570) {
    const uint32_t driver = ctx.ecx;
    if (!net_career::Ours() || !OpenCity()) return __imp__sub_001E5570(ctx, base);
    const FirstPlayer here;
    const uint32_t flash = FlashOf(LocalPlayer());
    const uint16_t event = flash && G<uint8_t>(flash) && !R32(driver + kDriverState) ? EventOf(driver) : uint16_t(0);
    if (!event || net_career::Allowed(ctx, event)) return __imp__sub_001E5570(ctx, base);
    const LightsOff lights(flash);
    __imp__sub_001E5570(ctx, base);
    const uint32_t place = ThisCall(ctx, kDriverPlace, driver, {});
    net_motion::Pose car;
    const float reach = G<float>(kReach);
    if (place && LocalCar(car) && net_motion::DistanceSquared(car.pos, ReadVec(place)) < reach * reach)
        net_career::Ask(ctx, event);
}

// One who stands in the city, each frame: thiscall(). He looks for the lights last of all, and notes that they are off
X86_EXTERN_FUNC(__imp__sub_00266660);
X86_FUNC(sub_00266660) {
    const uint32_t him = ctx.ecx;
    if (!net_career::Ours() || !OpenCity()) return __imp__sub_00266660(ctx, base);
    const uint8_t begun = G<uint8_t>(him + kBegun);
    const LightsOff lights(FlashOf(LocalPlayer()));
    G<uint8_t>(him + kBegun) = G<uint8_t>(him + kSeen) = 0;
    __imp__sub_00266660(ctx, base);
    G<uint8_t>(him + kBegun) = begun;
    const uint32_t spot = R32(him + kSpot), city = TheCity(), matrix = CarMatrix(LocalPlayer());
    if (!lights.Were() || !G<uint8_t>(him + kSeen) || !city_parts::Filled(spot) || !matrix) return;
    if (ThisCall(ctx, kIsNear, city,
                 {spot + kSpotPlace, R32(spot + kSpotHeight), R32(city + kCityReach), matrix + kMatrixPlace, 0, 0, 0}) &
        0xFF)
        net_career::Ask(ctx, NextEvent(him));
}
