#include "game/net_career.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <string>

#include "common/net_words.h"
#include "common/party.h"
#include "common/party_career.h"
#include "common/utf8.h"
#include "core/log.h"
#include "game/city_parts.h"
#include "game/menus.h"
#include "game/net_menu.h"
#include "game/net_rivals.h"
#include "game/net_session.h"

using namespace net_session;
using menus::ThisCall;
using party::CareerProgress;

namespace {

// of the career manager
constexpr uint32_t kSave = 0xC, kToSave = 0x20, kState = 0x24, kNextState = 0x2C;
constexpr uint32_t kChangeCity = 2, kCruising = 3, kRacing = 4, kMovie = 5, kNextStep = 6, kToGarage = 7;  // its states
constexpr uint32_t kStartEvent = 0x277990;    // thiscall(event)
constexpr uint32_t kPrepareRace = 0x277AE0;   // thiscall(event): fills the next config
constexpr uint32_t kPrepareCity = 0x277350;   // thiscall(city): the same
constexpr uint32_t kReportResult = 0x277EE0;  // thiscall(result), 0 for the first place: what the race opens
constexpr uint32_t kForgetPlans = 0x277BF0;   // thiscall(): no next state
constexpr uint32_t kMovieSeen = 0x2772D0;     // thiscall(): the step goes on to its next movie, or is over

// of the save
constexpr uint32_t kCities = 0xC, kSteps = 0x10, kCash = 0xACC;
constexpr uint32_t kLookForSteps = 0x27C110, kBeginStep = 0x279210;  // thiscall() on [save + kSteps]
constexpr uint32_t kStepIdle = 0x2783D0, kGoOnWithStep = 0x279370;   // the same
constexpr uint32_t kRacesFrom = 0xA5C, kRacesTo = 0xA60, kRaceSize = 0x4C;
constexpr uint32_t kTournamentsFrom = 0xA6C, kTournamentsTo = 0xA70, kTournamentSize = 0x50, kTournamentState = 0x4C;
constexpr uint32_t kEventId = 4, kEventRace = 6, kEventCity = 8, kEventFlags = 0x24, kEventCash = 0x28;  // of both
constexpr uint32_t kCityOpen = 0x289CE0;               // thiscall(city) on [save + kCities]
constexpr uint32_t kEventRival = 9, kEventClub = 0xA;  // int8, of both: whose race it is, -1 for nobody's
constexpr uint32_t kStepsDoneFrom = 0x88, kStepsDoneTo = 0x8C, kStepDoneSize = 8;  // of the steps: uint16 the kind
constexpr uint32_t kTokyoStep = 103;
// one for each rival who has shown up: his city, uint16 his number there, uint8 the races won against him
constexpr uint32_t kRivalsFrom = 0xA94, kRivalsTo = 0xA98, kRivalSize = 16;
constexpr uint32_t kRivalCity = 4, kRivalNumber = 8, kRivalWon = 0xC;
constexpr uint32_t kRivalsOver = 0xAA0;                            // uint8 for each of ten rivals, city after city
constexpr uint32_t kClubLists = 0x10, kClubs = 0x20;               // [[the manager + kClubLists] + kClubs]
constexpr uint32_t kClubWon = 0x36, kClubSize = 7, kClubCity = 2;  // uint8 for each club and city
constexpr uint32_t kFindRace = 0x27EFF0;                           // thiscall(event): its index, -1 for none
constexpr uint32_t kRaceAt = 0x27F010;                             // thiscall(index): the race
constexpr uint32_t kRaceUnderway = 0x27F030;    // thiscall(): the race of the event that was started, or 0
constexpr uint32_t kFindTournament = 0x27F0B0;  // thiscall(event): its index, -1 for none
// thiscall(index): takes a tournament off its list and puts its next race with the others, whose index it tells. For one
// that is about to start: 0x1D62D0 puts it back when it is called off
constexpr uint32_t kTournamentRace = 0x283370;
constexpr uint32_t kFindEvent = 0x2808A0;  // thiscall(event): of either list, or 0

constexpr uint32_t kGarageCars = 0x53F80C;  // uint8: how many the save has
constexpr uint32_t kSaveSoon = 0x557648;    // uint8
constexpr uint32_t kSetUpRace = 0x26B8E0;   // thiscall(city, race) on a game config
constexpr uint32_t kRivalCars = 0x274;
constexpr uint32_t kGrid = 0x3D4;      // a bit for each place of the start with a rival, of as many as the race has
constexpr uint32_t kHelperRivals = 5;  // in a race that is not in the save here
constexpr uint32_t kDefault = 4;       // of traffic and pedestrians: as many as the game likes

constexpr uint32_t kCityList = 0x557EE4, kCityListSize = 0x50, kRaceNames = 0x18;
constexpr uint32_t kCityRaces = 0x20, kTrackSize = 0x30, kTrackRivals = 0xF;  // each race: int8 how many it has
constexpr uint32_t kText = 0xEA750, kTexts = 0x507E08;  // thiscall(key): a record, its letters at [+8]

constexpr uint32_t kMenuList = 0xFC, kListTab = 0x258, kListRows = 0x238;
constexpr uint32_t kAddRow = 0x348BE0;      // thiscall(row, 0, kind, action[4]) on it
constexpr uint32_t kSetRowText = 0x348D70;  // thiscall(row, column, text) on it
constexpr uint32_t kRowPicked = 0x18DB10;

constexpr uint32_t kPlates = 0x1CB7D0;    // thiscall(view): the names over the players' cars
constexpr uint32_t kSlotEvents = 0x12E0;  // of the career's city: 12 bytes for each race it shows, the event first

constexpr uint32_t kRace = 0x533E24;  // +4 the race underway, with a record for each player from its start
constexpr uint32_t kRacerSize = 0xB8, kRacerFirst = 0xF5;  // whether the player came first, as the result tells it

constexpr double kLookEvery = 1, kAskEvery = 2.5;  // seconds
constexpr double kAskAgain = 8;                    // for the same race, where the player stands on its start
constexpr uint32_t kNone = 0xFFFFFFFF;

double g_looked = 0, g_asked = 0;
uint16_t g_asked_for = 0;
uint16_t g_race = 0, g_event = 0;  // the race underway for the room, and its number in the save here if it has it
uint8_t g_cities = 1;
bool g_going = false;   // the career's own functions are being used by us
bool g_counts = false;  // the race underway is one that this save has open
int32_t g_paid = 0;     // for it, here
struct {
    bool set = false, away = false;
    uint8_t city = 0;
    net_motion::Pose pose{};
} g_return;  // where the car was as a race began

struct Going {
    Going() { g_going = true; }
    ~Going() { g_going = false; }
};

uint32_t Save() {
    const uint32_t manager = R32(kCareerMgr);
    return manager ? R32(manager + kSave) : 0;
}

std::string GameText(X86Context& ctx, const std::string& key) {
    const uint32_t esp = ctx.esp;
    ctx.esp -= uint32_t(key.size() + 4) & ~3u;
    const uint32_t at = ctx.esp;
    std::memcpy(HostPtr(at), key.c_str(), key.size() + 1);
    const uint32_t record = ThisCall(ctx, kText, kTexts, {at});
    ctx.esp = esp;
    const uint32_t letters = record ? R32(record + 8) : 0;
    if (!city_parts::Filled(letters)) return {};
    const auto* text = static_cast<const char16_t*>(HostPtr(letters));
    size_t length = 0;
    while (length < 64 && text[length]) length++;
    const std::string found = utf8::From({text, length});
    return found.starts_with("!!") ? std::string{} : found;  // how the game marks a key it does not have
}

std::string RaceName(X86Context& ctx, uint16_t race) {
    const uint32_t cities = R32(kCityList);
    const uint32_t names = cities ? R32(cities + party::RaceCity(race) * kCityListSize + kRaceNames) : 0;
    const uint32_t name = city_parts::Filled(names) ? R32(names + uint32_t(party::RaceIndex(race)) * 4) : 0;
    if (city_parts::Filled(name)) {
        const std::string key = ReadCString(name, 64), text = key.empty() ? key : GameText(ctx, "CM_" + key);
        if (!text.empty()) return text;
    }
    return net_words::With(net_words::RaceN, {std::to_string(party::RaceIndex(race) + 1)});
}

bool AskCityOpen(X86Context& ctx, uint8_t city) {
    const uint32_t save = Save(), cities = save ? R32(save + kCities) : 0;
    if (city_parts::Filled(cities) && ThisCall(ctx, kCityOpen, cities, {city}) & 0xFF) g_cities |= uint8_t(1 << city);
    return net_career::CityOpen(city);
}

// What a race pays is the best that the room did, however many of it came to the end here
void Pay(uint32_t save, int32_t amount) {
    if (amount <= g_paid) return;
    G<int32_t>(save + kCash) += amount - g_paid;
    g_paid = amount;
}

int32_t FirstPrize(X86Context& ctx, uint32_t save) {
    const uint32_t race = ThisCall(ctx, kRaceUnderway, save, {});
    return race ? int32_t(std::clamp(G<float>(race + kEventCash), 0.0f, 1e7f)) : 0;
}

// Of a race or a tournament, which stands for its next race
uint16_t KeyAt(uint32_t at) {
    return city_parts::Filled(at) ? party::RaceKey(G<uint8_t>(at + kEventCity), G<int16_t>(at + kEventRace))
                                  : uint16_t(0);
}
uint16_t KeyOf(X86Context& ctx, uint16_t event) {
    const uint32_t save = Save();
    return save && event ? KeyAt(ThisCall(ctx, kFindEvent, save, {event})) : uint16_t(0);
}

// All that the save has open: found(where it is, party::SyncCareerEvent's flags)
template <class Found>
void EachOpen(X86Context& ctx, uint32_t save, Found found) {
    const uint32_t race = R32(save + kRacesFrom), races_end = R32(save + kRacesTo);
    for (uint32_t at = race; city_parts::Filled(race) && at + kRaceSize <= races_end && at < race + 64 * kRaceSize;
         at += kRaceSize)
        found(at, uint8_t(G<uint8_t>(at + kEventFlags) & 1 ? 2 : 0));
    const uint32_t first = R32(save + kTournamentsFrom), last = R32(save + kTournamentsTo);
    for (uint32_t i = 0; city_parts::Filled(first) && first + (i + 1) * kTournamentSize <= last && i < 32; i++)
        if (const uint32_t at = first + i * kTournamentSize; G<uint8_t>(at + kTournamentState) == 2)  // and not won
            found(at, uint8_t(1));
    // those of a series are hidden among the tournaments
    for (const uint16_t event : net_rivals::SeriesRaces())
        if (const uint32_t at = ThisCall(ctx, kFindEvent, save, {event}); city_parts::Filled(at)) found(at, uint8_t(2));
}

uint16_t EventOfKey(X86Context& ctx, uint32_t save, uint16_t race) {
    uint16_t event = 0;
    EachOpen(ctx, save, [&](uint32_t at, uint8_t) {
        if (!event && KeyAt(at) == race) event = G<uint16_t>(at + kEventId);
    });
    return event;
}

uint8_t LineAt(uint32_t at) {
    const int8_t rival = G<int8_t>(at + kEventRival), club = G<int8_t>(at + kEventClub);
    if (rival >= 0 && rival < int(party::kCityRivals)) return uint8_t(party::kRivalLine + rival);
    if (club >= 0 && club < int(party::kClubs)) return uint8_t(party::kClubLine + club);
    return party::kStoryLine;
}

// How far the save is along each line (party::CareerProgress::reached)
void Measure(uint32_t save, CareerProgress& out) {
    const uint32_t steps = R32(save + kSteps), done = steps ? R32(steps + kStepsDoneFrom) : 0;
    for (uint32_t at = done; city_parts::Filled(done) && at < R32(steps + kStepsDoneTo); at += kStepDoneSize)
        if (G<uint16_t>(at) != kTokyoStep) out.steps++;
    for (uint8_t city = 0; city < 3; city++)
        out.reached[city][party::kStoryLine] = uint8_t(std::min(out.steps + 1, 255));
    out.reached[3][party::kStoryLine] = 1;  // Tokyo stands beside the story, and is open from the start

    const uint32_t rivals = R32(save + kRivalsFrom), rivals_end = R32(save + kRivalsTo);
    for (uint32_t at = rivals; city_parts::Filled(rivals) && at < rivals_end; at += kRivalSize) {
        const uint32_t city = R32(at + kRivalCity), number = G<uint16_t>(at + kRivalNumber);
        if (city < 4 && number < party::kCityRivals)
            out.reached[city][party::kRivalLine + number] = uint8_t(1 + std::min<int>(G<uint8_t>(at + kRivalWon), 250));
    }
    for (uint32_t i = 0; i < 4 * party::kCityRivals; i++)
        if (G<uint8_t>(save + kRivalsOver + i))
            out.reached[i / party::kCityRivals][party::kRivalLine + i % party::kCityRivals] = 255;

    const uint32_t lists = R32(R32(kCareerMgr) + kClubLists), clubs = lists ? R32(lists + kClubs) : 0;
    for (uint32_t i = 0; city_parts::Filled(clubs) && i < party::kClubs; i++)
        for (uint32_t city = 0; city < 3; city++) {
            const uint8_t won = G<uint8_t>(clubs + i * kClubSize + kClubWon + city * kClubCity);
            if (won) out.reached[city][party::kClubLine + i] = uint8_t(1 + std::min<int>(won, 250));
        }
}

struct Found {
    CareerProgress save{};
    party::SyncCareerEvent events[party::kMaxSyncEvents]{};

    void Add(X86Context& ctx, uint32_t at, uint8_t flags) {
        const uint16_t key = KeyAt(at);
        const uint8_t line = LineAt(at);
        const auto known = save.active_events.begin() + save.active_count;
        if (!key || known == save.active_events.end() || std::find(save.active_events.begin(), known, key) != known)
            return;
        party::SyncCareerEvent& e = events[save.active_count];
        save.active_lines[save.active_count] = line;
        save.active_events[save.active_count++] = key;
        uint8_t& reached = save.reached[party::RaceCity(key)][line];
        reached = std::max<uint8_t>(reached, 1);
        const float cash = G<float>(at + kEventCash);
        e = {.race = key, .city = party::RaceCity(key), .flags = flags};
        e.cash = cash > 0 && cash < 1e9f ? uint32_t(cash) : 0;
        const std::string name = RaceName(ctx, key);
        size_t length = std::min(name.size(), e.name.size() - 1);
        while (length < name.size() && length && (name[length] & 0xC0) == 0x80) length--;
        std::memcpy(e.name.data(), name.data(), length);
    }
};

// What the save here has open, told to the room when it changes
void Look(X86Context& ctx) {
    const uint32_t save = Save();
    if (!save) return;
    Found found;
    found.save.valid = 1;
    g_cities = 1;
    for (uint8_t city = 1; city < 4; city++) AskCityOpen(ctx, city);
    found.save.unlocked_cities_mask = g_cities;
    found.save.cash = uint32_t(std::max(G<int32_t>(save + kCash), 0));
    Measure(save, found.save);
    EachOpen(ctx, save, [&](uint32_t at, uint8_t flags) { found.Add(ctx, at, flags); });

    // names for as many as there is room to send, this city's first
    CareerProgress& out = found.save;
    for (bool here : {true, false})
        for (uint16_t i = 0; i < out.active_count && out.detail_count < out.event_details.size(); i++)
            if ((found.events[i].city == City()) == here) out.event_details[out.detail_count++] = found.events[i];
    party::UpdateLocalCareerProgress(out);
}

bool Alone() { return !party::Active() || party::Now().members < 2; }

party_career::Answer MayStart(X86Context& ctx, const party::Room& room, uint8_t city, uint16_t race) {
    if (city >= 4) return {};
    if (!Alone()) return party_career::CanStart(room, city, race);
    // others may be in the game's session without the room's: nobody would start with them
    return {R32(R32(kGameConfig) + kMaxPlayers) < 2 && AskCityOpen(ctx, city)};
}

// The career goes on by steps: a movie, the way to the garage for a car, a race that must be run, the city. The game
// takes the next one between two stages (0x278270), and a network game never comes by there. Here the city's steps are
// taken up to the one that waits for the player: movies count as seen, a race stays open to be driven to.
void TakeSteps(X86Context& ctx, uint32_t steps) {
    const uint32_t manager = R32(kCareerMgr);
    for (int i = 0; G<uint8_t>(kGarageCars) && i < 40; i++) {  // a new save takes about ten
        ThisCall(ctx, kLookForSteps, steps, {});
        ThisCall(ctx, kBeginStep, steps, {});
        const bool idle = ThisCall(ctx, kStepIdle, steps, {}) & 0xFF;
        ThisCall(ctx, kGoOnWithStep, steps, {});
        const uint32_t state = R32(manager + kNextState);
        if (state == kRacing) break;
        W32(manager + kNextState, kCruising);
        if (state == kMovie)
            ThisCall(ctx, kMovieSeen, manager, {});
        else if (state != kToGarage && idle == bool(ThisCall(ctx, kStepIdle, steps, {}) & 0xFF))
            break;  // nothing has changed. The way to the garage is over when asked again with a car
    }
}

uint32_t MostRivals(uint8_t city, uint16_t race) {
    const uint32_t races = R32(R32(kCityList) + city * kCityListSize + kCityRaces);
    return races ? std::min(uint32_t(G<uint8_t>(races + party::RaceIndex(race) * kTrackSize + kTrackRivals)), 8u) : 0;
}

// The config's own count is 100 in most races, "as many as there are places"
uint32_t RivalsOf(uint32_t config, uint8_t city, uint16_t race) {
    return uint32_t(std::popcount(R32(config + kGrid) & ((1u << MostRivals(city, race)) - 1)));
}

void TellHosts(uint32_t next, uint16_t race) {
    if (party::Now().state != party::State::Hosting) return;
    party::RaceSettings told = party::GetRaceSettings();
    told.launch_seq++;
    told.is_career = 1;
    told.mode = uint8_t(R32(next + kMode));
    const uint8_t city = told.city = uint8_t(R32(next + kCity));
    told.traffic = uint8_t(std::min(R32(next + kTraffic), kDefault));
    told.peds = uint8_t(std::min(R32(next + kPeople), kDefault));
    told.grid = R32(next + kGrid);
    told.opponents = race ? uint8_t(RivalsOf(next, city, race)) : uint8_t(0);
    told.has_ai_block = race != 0;
    told.career_race = race;
    told.race_name = {};
    if (race) std::memcpy(told.ai_vehicle_block.data(), HostPtr(next + kRivalCars), told.ai_vehicle_block.size());
    party::SetRaceSettings(told);
    if (race)
        party::BeginRaceBarrier(told.launch_seq);
    else
        party::ClearRaceBarrier();
}

void AddReturnRow(X86Context& ctx) {
    if (!Online() || !net_menu::IsCareerSession() || OpenCity() || !Hosting()) return;
    const uint32_t menus = menus::All(), list = menus ? R32(menus + kMenuList) : 0;
    const uint32_t tab = list ? R32(list + kListTab) : 4, row = tab < 4 ? R32(list + kListRows + tab * 4) : 0;
    if (!row || row >= 12) return;  // what a page of the game's list holds
    for (uint32_t i = 0; i < row; i++)
        if (R32(list + 0xEC + i * 0x10) == net_career::kReturnRow) return;
    const uint32_t added = ThisCall(ctx, kAddRow, list, {row, 0, 0, net_career::kReturnRow, kRowPicked, 0, 2});
    const std::u16string label = utf8::To16(net_words::Get(net_words::BackToRoam));
    const uint32_t esp = ctx.esp;
    ctx.esp -= uint32_t((label.size() + 1) * 2 + 3) & ~3u;
    std::memcpy(HostPtr(ctx.esp), label.c_str(), (label.size() + 1) * 2);
    ThisCall(ctx, kSetRowText, list, {added, 2, ctx.esp});
    ctx.esp = esp;
}

}  // namespace

namespace net_career {

bool CityOpen(uint8_t city) { return city < 4 && g_cities >> city & 1; }
void LookAgain() { g_looked = 0; }

bool Ours() { return Online() && net_menu::IsCareerSession() && !g_going; }

bool Allowed(X86Context& ctx, uint16_t event) {
    return MayStart(ctx, party::Snapshot(), City(), KeyOf(ctx, event)).yes;
}

void Ask(X86Context& ctx, uint16_t event) {
    const uint8_t city = City();
    const double now = net_motion::Now();
    const uint16_t race = KeyOf(ctx, event);
    if (!race || city >= 4 || now - g_asked < (event == g_asked_for ? kAskAgain : kAskEvery)) return;
    g_asked = now;
    g_asked_for = event;
    const party::Room room = party::Snapshot();
    const party_career::Answer answer = MayStart(ctx, room, city, race);
    if (!answer.yes) {
        party::PostNotice(net_words::Get(net_words::RaceLocked),
                          answer.held_by == party::kNoSlot
                              ? net_words::Get(net_words::RaceLockedText)
                              : net_words::With(net_words::RaceLockedBy, {std::to_string(answer.held_by + 1)}),
                          false);
        return;
    }
    if (Alone()) {
        net_career::Launch(ctx, city, race);
    } else if (!room.proposal.active || room.proposal.committed) {
        party::ProposeActivity(party::ActivityKind::CareerRace, city, race, RaceName(ctx, race));
    }
}

bool Launch(X86Context& ctx, uint8_t city, uint16_t race) {
    const uint32_t manager = R32(kCareerMgr), save = Save(), next = R32(kGameConfigNext);
    if (!save || !next || !race || city >= 4) return false;

    // the event in the save here: a tournament stands for its next race
    const uint16_t event = EventOfKey(ctx, save, race);
    uint32_t index = event ? ThisCall(ctx, kFindTournament, save, {event}) : kNone;
    if (index != kNone)
        index = ThisCall(ctx, kTournamentRace, save, {index});
    else if (event)
        index = ThisCall(ctx, kFindRace, save, {event});
    const uint32_t entry = index == kNone ? 0 : ThisCall(ctx, kRaceAt, save, {index});

    g_race = race;
    g_event = city_parts::Filled(entry) ? event : uint16_t(0);
    g_counts = city_parts::Filled(entry);
    g_paid = 0;
    const Session session = Keep();
    const Going going;
    if (OpenCity()) g_return = {.set = LocalCar(g_return.pose), .city = City(), .pose = g_return.pose};
    if (city_parts::Filled(entry)) {
        const uint32_t own = G<uint16_t>(entry + kEventId);
        // The rivals get the places that a full session would leave, which are none: they are the ones a player alone meets
        const uint32_t config = R32(kGameConfig), players = R32(config + kMaxPlayers);
        W32(config + kMaxPlayers, 1);
        ThisCall(ctx, kStartEvent, manager, {own});
        net_rivals::PrepareSeries(ctx, next, event);
        ThisCall(ctx, kPrepareRace, manager, {own});
        // which has set how many again
        if (!net_rivals::PrepareSeries(ctx, next, event) && Hosting()) net_rivals::Balance(ctx, next, entry);
        W32(config + kMaxPlayers, players);
        W32(manager + kState, kRacing);
    } else {
        // not among those of this save: the same track without the career behind it
        ThisCall(ctx, kSetUpRace, next, {city, uint32_t(party::RaceIndex(race))});
        W32(next + kTraffic, kDefault);
        W32(next + kPeople, kDefault);
        net_rivals::Draw(ctx, next, std::min(MostRivals(city, race), kHelperRivals));
    }
    Restore(next, session);
    W32(kGameRules, 2);
    net_menu::SetPendingCareerRace(race, uint8_t(RivalsOf(next, city, race)));
    TellHosts(next, race);
    LOGR("net_career: race %d of city %u, %s", party::RaceIndex(race), unsigned(city),
         event ? ("event " + std::to_string(event) + " here").c_str() : "helping");
    LoadNextCity(ctx);
    return true;
}

bool GoToCity(X86Context& ctx, uint8_t city) {
    const uint32_t manager = R32(kCareerMgr), next = R32(kGameConfigNext);
    if (!next || city >= 4) return false;
    const Session session = Keep();
    const Going going;
    if (city != g_return.city) g_return = {};
    net_menu::ClearPendingCareerRace();
    if (net_menu::IsCareerSession() && Save()) {
        W32(kGameRules, 2);
        ThisCall(ctx, kPrepareCity, manager, {city});
        W32(manager + kState, kCruising);
        W32(manager + kNextState, kCruising);
        W32(next + kMode, 1);
    } else {
        W32(next + kMode, 0);
    }
    W32(next + kCity, city);
    W32(next + kTraffic, kDefault);
    W32(next + kPeople, kDefault);
    Restore(next, session);
    if (net_menu::IsCareerSession()) TellHosts(next, 0);
    LOGI("net_career: to city %u", unsigned(city));
    LoadNextCity(ctx);
    return true;
}

void AskReturn(X86Context& ctx) {
    const uint8_t city = City() < 4 ? City() : 0;
    if (party::Active())
        party::IssueCareerCommand(party::CareerCmdKind::ReturnToCity, city, 0, {});
    else
        GoToCity(ctx, city);
}

void CatchUp(X86Context& ctx, uint8_t city) {
    const uint32_t manager = R32(kCareerMgr), save = Save(), next = R32(kGameConfigNext);
    const uint32_t steps = save ? R32(save + kSteps) : 0;
    if (!steps || !next || city >= 4) return;
    std::array<uint8_t, kConfigSize> kept;
    std::memcpy(kept.data(), HostPtr(next), kept.size());
    const uint32_t rules = R32(kGameRules), was = (R32(save + kRacesTo) - R32(save + kRacesFrom)) / kRaceSize;
    {
        const Going going;
        W32(kGameRules, 2);
        ThisCall(ctx, kForgetPlans, manager, {});
        ThisCall(ctx, kPrepareCity, manager, {city});
        // a series goes on as its races are won, and would count the last one again
        if (!net_rivals::InSeries()) TakeSteps(ctx, steps);
        W32(manager + kState, kCruising);
        W32(manager + kNextState, kCruising);
        W32(kGameRules, rules);
    }
    std::memcpy(HostPtr(next), kept.data(), kept.size());
    const uint32_t now = (R32(save + kRacesTo) - R32(save + kRacesFrom)) / kRaceSize;
    if (now != was) G<uint8_t>(manager + kToSave) = G<uint8_t>(kSaveSoon) = 1;
    LookAgain();
    LOGR("net_career: city %u with %u cars, races open %u -> %u", unsigned(city), unsigned(G<uint8_t>(kGarageCars)),
         was, now);
}

bool Counts() { return g_counts; }

bool Prize(X86Context& ctx, uint16_t race, bool already, int32_t& cash) {
    const uint16_t event = race == g_race ? g_event : uint16_t(0);
    const uint32_t manager = R32(kCareerMgr), save = Save();
    if (!save) return false;
    if (!already) {
        const Going going;
        const uint32_t rules = R32(kGameRules);
        W32(kGameRules, 2);
        if (R32(manager + kState) != kRacing && event && ThisCall(ctx, kFindRace, save, {event}) != kNone) {
            ThisCall(ctx, kStartEvent, manager, {event});
            W32(manager + kState, kRacing);
        }
        if (R32(manager + kState) == kRacing) {
            // the money of the first place, before the result makes another race of it
            Pay(save, FirstPrize(ctx, save));
            ThisCall(ctx, kReportResult, manager, {0});
        }
        W32(kGameRules, rules);
        G<uint8_t>(manager + kToSave) = 1;
    }
    if (g_counts && net_rivals::SeriesWon(event)) {
        const Going going;
        const uint32_t rules = R32(kGameRules), next = R32(kGameConfigNext);
        std::array<uint8_t, kConfigSize> kept;
        std::memcpy(kept.data(), HostPtr(next), kept.size());
        W32(kGameRules, 2);
        TakeSteps(ctx, R32(save + kSteps));
        W32(manager + kNextState, kCruising);
        W32(kGameRules, rules);
        std::memcpy(HostPtr(next), kept.data(), kept.size());
        LOGI("net_career: race %u of a series won%s", unsigned(event), net_rivals::InSeries() ? "" : ", its last");
    }
    cash = g_paid;
    LookAgain();
    return true;
}

void Tick(X86Context& ctx, uint32_t stage, uint32_t screen) {
    if (!Online() && !party::Active()) {
        g_return = {};
        return;
    }
    if (const double now = net_motion::Now(); now - g_looked >= kLookEvery) {
        g_looked = now;
        Look(ctx);
    }
    if (!g_return.set || stage != kCityStage || !Online()) return;
    if (!OpenCity()) {
        g_return.away = true;
    } else if (net_motion::Pose car; g_return.away && !screen && LocalCar(car)) {
        if (City() == g_return.city) PutLocalCar(ctx, g_return.pose);
        g_return = {};
    }
}

}  // namespace net_career

// The money of the place reached: thiscall() on the race. Only a career's race pays, and a network game is not one
X86_EXTERN_FUNC(__imp__sub_001CFC50);
X86_FUNC(sub_001CFC50) {
    const uint32_t save = Save();
    if (!Online() || OpenCity() || !g_counts || !save) return __imp__sub_001CFC50(ctx, base);
    const uint32_t rules = R32(kGameRules);
    const int32_t before = G<int32_t>(save + kCash);
    W32(kGameRules, 2);
    __imp__sub_001CFC50(ctx, base);
    W32(kGameRules, rules);
    const int32_t place = G<int32_t>(save + kCash) - before;
    G<int32_t>(save + kCash) = before;
    const bool first = G<uint8_t>(R32(R32(kRace) + 4) + LocalSlot() * kRacerSize + kRacerFirst);
    Pay(save, first ? FirstPrize(ctx, save) : place);
}

// Hooks that give a network city what the career's has. At 0x1CD7EC (on_true = 0x1CD7F5): its races and rivals
bool AllowMultiplayerCareerWorld(X86Context& ctx, uint8_t*) {
    return Online() && OpenCity() && net_menu::CareerWanted() && R32(ctx.esp + 0x24) && Save() &&
           AskCityOpen(ctx, City());
}

// at 0x1CD816 (on_true = 0x1CD81F): the save they go by
bool AllowMultiplayerCareerMarkers(X86Context& ctx, uint8_t*) {
    return Online() && OpenCity() && net_menu::CareerWanted() && Save() && AskCityOpen(ctx, City());
}

// at 0x1D19A9 (on_true = 0x1D19B2): the signs of the races, [city + 0x1248], which it hides with more than one player
bool AllowMultiplayerCareerBeacons(X86Context& ctx, uint8_t*) {
    return Online() && net_menu::IsCareerSession() && OpenCity() && ctx.esi && R32(ctx.esi + 0x1248);
}

// at 0x2C0D24 (on_true = 0x2C0D31): the large map on the Back button
bool AllowMultiplayerCareerMap(X86Context&, uint8_t*) { return Online() && net_menu::IsCareerSession() && OpenCity(); }

// What is written over the cars in the career's city: thiscall(view). It has the rivals' alone
X86_EXTERN_FUNC(__imp__sub_001D7BF0);
X86_FUNC(sub_001D7BF0) {
    const uint32_t self = ctx.ecx, view = R32(ctx.esp + 4);
    __imp__sub_001D7BF0(ctx, base);
    if (Online() && self) ThisCall(ctx, kPlates, self, {view});
}

// The ways into a race of the career, each of which would take one player alone. All go to Ask() instead.
namespace {

uint16_t EventOfSlot(uint32_t city, uint32_t slot) { return city ? G<uint16_t>(city + kSlotEvents + slot * 12) : 0; }

using net_career::Ask;
using net_career::Ours;
using Imp = void (*)(X86Context&, uint8_t*);
void SlotWay(X86Context& ctx, uint8_t* base, Imp imp) {
    if (!Ours()) return imp(ctx, base);
    Ask(ctx, EventOfSlot(ctx.ecx, R32(ctx.esp + 4)));
    Return(ctx, 0, 1);
}
void EventWay(X86Context& ctx, uint8_t* base, Imp imp, uint32_t arguments) {
    if (!Ours()) return imp(ctx, base);
    Ask(ctx, G<uint16_t>(ctx.esp + 4));
    Return(ctx, 0, arguments);
}

}  // namespace

// driving up to one: thiscall(slot), and what it calls for a race, thiscall(event), or a tournament, thiscall(event, club)
X86_EXTERN_FUNC(__imp__sub_001D8A10);
X86_FUNC(sub_001D8A10) { SlotWay(ctx, base, __imp__sub_001D8A10); }
X86_EXTERN_FUNC(__imp__sub_001D65C0);
X86_FUNC(sub_001D65C0) { EventWay(ctx, base, __imp__sub_001D65C0, 1); }
X86_EXTERN_FUNC(__imp__sub_001D6680);
X86_FUNC(sub_001D6680) { EventWay(ctx, base, __imp__sub_001D6680, 2); }

// flashing the lights at a rival, who drives ahead to the start: thiscall(slot)
X86_EXTERN_FUNC(__imp__sub_001D8740);
X86_FUNC(sub_001D8740) { SlotWay(ctx, base, __imp__sub_001D8740); }
X86_EXTERN_FUNC(__imp__sub_001D88A0);
X86_FUNC(sub_001D88A0) { SlotWay(ctx, base, __imp__sub_001D88A0); }

// whether a rival takes the challenge: thiscall(4 arguments), with the race in ebx where 0x1D9124 calls it
X86_EXTERN_FUNC(__imp__sub_001D1550);
X86_FUNC(sub_001D1550) {
    const uint32_t race = ctx.ebx;
    __imp__sub_001D1550(ctx, base);
    if (!Ours() || !(ctx.eax & 0xFF)) return;
    if (city_parts::Filled(race)) Ask(ctx, G<uint16_t>(race + kEventId));
    ctx.eax &= ~0xFFu;
}

// from the manager itself, as by a menu: thiscall(event)
X86_EXTERN_FUNC(__imp__sub_00277990);
X86_FUNC(sub_00277990) { EventWay(ctx, base, __imp__sub_00277990, 1); }

// from the map and the list of races: thiscall(event), after which the manager would go on by itself
X86_EXTERN_FUNC(__imp__sub_00277AE0);
X86_FUNC(sub_00277AE0) {
    if (Ours() && ctx.ecx) W32(ctx.ecx + kNextState, kCruising);
    EventWay(ctx, base, __imp__sub_00277AE0, 1);
}

// The manager goes on to its next state: thiscall(stays in the stage)
X86_EXTERN_FUNC(__imp__sub_002779D0);
X86_FUNC(sub_002779D0) {
    if (Ours() && ctx.ecx && !(R32(ctx.esp + 4) & 0xFF)) {
        const uint32_t next = R32(ctx.ecx + kNextState);
        if (next == kChangeCity || next == kRacing || next == kMovie || next == kNextStep) {
            W32(ctx.ecx + kNextState, 0);
            return Return(ctx, 0, 1);
        }
    }
    __imp__sub_002779D0(ctx, base);
}

// What comes after a race, of a tournament the next one: thiscall(), which makes the next config anew
X86_EXTERN_FUNC(__imp__sub_00278270);
X86_FUNC(sub_00278270) {
    const Session session = net_menu::IsCareerSession() ? Keep() : Session{};
    __imp__sub_00278270(ctx, base);
    Restore(R32(kGameConfigNext), session);
}

// The rivals' skill by the career's progress: thiscall(). It takes everyone after the first player for a rival, and
// the empty places of a network game have no car to read
X86_EXTERN_FUNC(__imp__sub_001E42D0);
X86_FUNC(sub_001E42D0) {
    if (Online()) return Return(ctx, 0, 0);
    __imp__sub_001E42D0(ctx, base);
}

// "Continue" after a race: thiscall()
X86_EXTERN_FUNC(__imp__sub_0016B7F0);
X86_FUNC(sub_0016B7F0) {
    if (!Online() || !net_menu::IsCareerSession()) return __imp__sub_0016B7F0(ctx, base);
    net_career::AskReturn(ctx);
    Return(ctx, 0, 0);
}

// The pause menu and the one after a race fill their lists: thiscall()
X86_EXTERN_FUNC(__imp__sub_0016BAD0);
X86_FUNC(sub_0016BAD0) {
    __imp__sub_0016BAD0(ctx, base);
    AddReturnRow(ctx);
}
X86_EXTERN_FUNC(__imp__sub_0016CA50);
X86_FUNC(sub_0016CA50) {
    __imp__sub_0016CA50(ctx, base);
    AddReturnRow(ctx);
}
X86_EXTERN_FUNC(__imp__sub_0016BFA0);
X86_FUNC(sub_0016BFA0) {
    __imp__sub_0016BFA0(ctx, base);
    AddReturnRow(ctx);
}
