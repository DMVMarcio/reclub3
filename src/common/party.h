#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

namespace party {

constexpr unsigned kCapacity = 4;
constexpr uint16_t kPort = 31030;
constexpr uint16_t kNpcPort = 31031;
constexpr uint8_t kNoSlot = 0xFF;
constexpr uint8_t kNoCity = 0xFF;
constexpr unsigned kMaxSyncEvents = 48;
constexpr unsigned kMaxSyncEventDetails = 24;
constexpr size_t kVehicleConfigSize = 0x108;
constexpr size_t kAiVehicleBlockSize = 0x164;  // 8 rivals of 0x2C bytes, and which places of the race they take

enum class Presence : uint8_t { Empty, Menu, Loading, Driving, Paused, Garage };

enum class State : uint8_t {
    Idle,
    Starting,
    Hosting,
    Joined,
    InvalidAddress,
    ListenFailed,
    ConnectionFailed,
    Disconnected,
    OtherVersion
};

enum class ActivityKind : uint8_t { None, CareerRace, ChangeCity };

enum class Vote : uint8_t { Pending, Accepted, Declined };

enum class CareerCmdKind : uint8_t { None = 0, LaunchEvent = 1, ReturnToCity = 2, ChangeCity = 3 };

constexpr uint8_t kNoLevel = 0xFF;
struct Member {
    Presence presence = Presence::Empty;
    uint8_t city = kNoCity;
    uint32_t ipv4 = 0;  // network byte order, host-observed peer IPv4
    uint16_t rtt_ms = 0;
    uint8_t car_level = kNoLevel;  // how fast the car is among all of the game's, 0 to 200
    std::array<float, 3> pos{};
};

// Every save numbers its events in its own way, and draws on its own which races it has. What names a race for all of
// them is its track, so `race` here and below is RaceKey(city, place in the city's list of races), 0 for none.
constexpr uint16_t RaceKey(uint8_t city, int race) {
    return city < 4 && race >= 0 && race < 0x3FF ? uint16_t(city << 10 | (race + 1)) : uint16_t(0);
}
constexpr int RaceIndex(uint16_t key) { return int(key & 0x3FF) - 1; }
constexpr uint8_t RaceCity(uint16_t key) { return uint8_t(key >> 10 & 3); }

// The career goes on along several lines at once: the story, each rival of a city, each club
constexpr uint8_t kStoryLine = 0, kRivalLine = 1, kClubLine = 11;
constexpr unsigned kCityRivals = 10, kClubs = 7, kLines = kClubLine + kClubs;

struct SyncCareerEvent {
    uint16_t race = 0;
    uint8_t city = 0;
    uint8_t flags = 0;  // bit 0: tournament, bit 1: hookman
    uint32_t cash = 0;
    std::array<char, 36> name{};
};

// Compact per-player Career save snapshot for adaptive co-op campaign progression.
struct CareerProgress {
    uint8_t valid = 0;
    uint8_t unlocked_cities_mask = 1;  // bit 0=SD, 1=ATL, 2=DET, 3=TOK
    uint16_t steps = 0;                // of the story, that are over
    uint16_t active_count = 0;
    uint16_t detail_count = 0;
    uint32_t cash = 0;
    std::array<uint16_t, kMaxSyncEvents> active_events{};
    std::array<uint8_t, kMaxSyncEvents> active_lines{};    // which line each of them is of
    std::array<std::array<uint8_t, kLines>, 4> reached{};  // along each line in each city, 0 before it is open
    std::array<SyncCareerEvent, kMaxSyncEventDetails> event_details{};
};

// A race of the career as a save keeps it: the game's own record after the pointer it begins with, the same in all of
// them but for the number it goes by. With it a computer starts the race of another one's save as that one would.
struct CareerEntry {
    enum Kind : uint8_t { Race, Tournament, Series };  // the last: one of a list that is run in order
    uint16_t race = 0;                                 // 0 for none
    Kind kind = Race;
    uint8_t reserved = 0;
    std::array<uint8_t, 0x48> data{};
    int Rival() const { return int8_t(data[5]); }                        // his number in the city, or below 0
    int Route() const { return int16_t(data[0x18] | data[0x19] << 8); }  // that he drives about on, or -1
};
constexpr unsigned kMaxEntries = 64, kMaxShared = 8, kMaxCityRivals = 3;
struct CareerEntries {
    uint32_t count = 0;
    uint32_t level = 0;  // that the save has come to, by which the rivals' cars are tuned
    std::array<CareerEntry, kMaxEntries> list{};
    bool operator==(const CareerEntries& other) const { return !std::memcmp(this, &other, sizeof(*this)); }
};

// What the host has all of the room put into each city, in this order: up to kMaxCityRivals who drive about, and then
// races that somebody does not have
struct SharedCareer {
    struct City {
        uint32_t rivals = 0, count = 0;
        std::array<CareerEntry, kMaxShared> list{};
    };
    std::array<City, 4> cities{};
    uint32_t level = 0;
    bool operator==(const SharedCareer& other) const { return !std::memcmp(this, &other, sizeof(*this)); }
};

// A rival who drives ahead to the start of his race, once somebody has flashed the lights at him
struct Lead {
    enum Phase : uint8_t { None, Leading, Arrived, Lost };
    uint32_t seq = 0;
    uint16_t race = 0;
    uint8_t by = kNoSlot, game_slot = 0;  // of the room and of the game: whom he waits for
    Phase phase = None;
};
struct Flash {
    uint32_t seq = 0;
    uint16_t race = 0;
    uint8_t by = kNoSlot, game_slot = 0;
};

// Replicated local vehicle configuration (0x108-byte mcVehicleConfig) broadcast on Garage exit so remote peers
// visually update a player's newly purchased, swapped, or customized car without restarting the session.
struct VehicleSync {
    uint32_t seq = 0;
    uint8_t valid = 0;
    uint8_t game_slot = 0;
    uint8_t use_arcade = 0;
    uint8_t reserved = 0;
    int16_t sel_car = 0;
    uint16_t reserved2 = 0;
    std::array<uint8_t, kVehicleConfigSize> data{};
};

struct Proposal {
    uint32_t id = 0;
    uint32_t membership_rev = 0;
    uint8_t proposer = kNoSlot;
    ActivityKind kind = ActivityKind::None;
    uint8_t city = kNoCity;
    uint16_t race = 0;
    std::array<char, 48> event_name{};
    std::array<Vote, kCapacity> votes{};
    bool active = false;
    bool committed = false;  // it stays as it was accepted until the next one

    bool Voting() const { return active && !committed; }
};

struct ActiveActivity {
    uint32_t id = 0;
    ActivityKind kind = ActivityKind::None;
    uint8_t city = kNoCity;
    uint16_t race = 0;
    std::array<char, 48> event_name{};
    bool completed = false;
    bool party_won = false;
    uint8_t winner_slot = kNoSlot;
    uint32_t reward_cash = 0;
};

// The settings of this computer.
inline bool g_street_garage = true;  // the garages of the streets open in a network game
inline bool g_career = true;         // its Cruise is the career's city, with races to be started together
inline bool g_shared_traffic = true;
inline bool g_show_new_cars = true;  // of a player coming out of the garage, at the price of a load
inline bool g_player_colour = true;  // on the maps: players are not drawn in the blue of the rivals
inline uint32_t g_traffic_cap = 48;
// whose car the rivals of a room's races are drawn for: the host's, as in the original game, or all of them
enum RivalLevel : uint32_t { kHostsCar, kSlowestCar, kAverageCar, kRivalLevels };
inline uint32_t g_rival_level = kAverageCar;
constexpr uint32_t kTrafficCaps[] = {16, 24, 32, 40, 48};

struct RaceSettings {
    uint32_t launch_seq = 0;
    uint8_t is_career = 0;  // 1 = Multiplayer Career session/race; 0 = Arcade System Link (never grants Career cash)
    uint8_t mode = 0;       // MC3 game config +0x18 mode (1 = CareerCruise, 4/5/... = race modes)
    uint8_t city = 0;
    uint8_t traffic = 4;    // 0=None, 1=Low, 2=Medium, 3=High, 4=Default
    uint8_t peds = 0;       // 0=None, 4=Default
    uint8_t opponents = 0;  // 0..7 AI bots
    uint8_t has_ai_block = 0;
    uint32_t grid = ~0u;  // with has_ai_block: one bit for each place of the start that a rival takes
    uint16_t career_race = 0;
    std::array<char, 64> race_name{};
    std::array<uint8_t, kAiVehicleBlockSize> ai_vehicle_block{};
};

// Synchronized two-phase race start barrier state (TCP_NODELAY immediate push).
struct BarrierState {
    uint32_t epoch = 0;
    uint8_t active = 0;
    uint8_t released = 0;
    uint8_t ready_mask = 0;
    uint8_t expected_mask = 0;
    uint32_t go_delay_ms = 0;
    uint64_t go_at_local_ms = 0;  // monotonic local steady_clock ms when everyone unfreezes together
};

// Synchronized Co-op Career transition command (launch race/tournament/Hookman or return to Career city).
struct CareerCommand {
    uint32_t seq = 0;
    CareerCmdKind kind = CareerCmdKind::None;
    uint8_t city = 0;
    uint16_t race = 0;
    uint8_t proposer = kNoSlot;
    std::array<char, 48> event_name{};
    CareerEntry entry{};  // of the race, from the save that has it
};

struct Room {
    State state = State::Idle;
    std::array<Presence, kCapacity> players{};
    std::array<Member, kCapacity> members{};
    std::array<CareerProgress, kCapacity> career{};
    std::array<VehicleSync, kCapacity> vehicles{};
    unsigned local = 0;
    uint32_t membership_rev = 0;
    uint32_t lobby_seq = 0;
    uint8_t city_authority = kNoSlot;
    uint8_t shared_cities_mask = 1;
    uint8_t career_guide_slot = 0;  // least-progressed active member driving shared Career world events
    Proposal proposal{};
    ActiveActivity activity{};
    RaceSettings race_settings{};
    BarrierState barrier{};
    CareerCommand career_cmd{};
    Lead lead{};
    Flash flash{};  // the last that came to the host, for it alone
};

// "--party-host" or "--party-join=<address>" on the command line, as in scripted runs
void Launch();

// The control connection lives independently of the guest image and its race lobby.
void Host(std::string_view local_ipv4);
void Join(std::string_view host_ipv4);
void Leave();
Room Snapshot();  // all of it, several kilobytes: Now() for what is asked again and again
bool Active();

// what the game asks of the room many times a frame
struct alignas(8) Standing {
    State state = State::Idle;
    uint8_t local = 0;
    uint8_t members = 0;
    uint8_t authority = kNoSlot;       // whose traffic the city has
    uint8_t authority_city = kNoCity;  // where it drives
    bool In() const { return state == State::Hosting || state == State::Joined; }
};
Standing Now();

// The player here, told by the game.
void Seen(Presence presence);
void UpdateLocal(Presence presence, uint8_t city, const std::array<float, 3>& pos);
void UpdateLocalCar(uint8_t level);
void UpdateLocalCareerProgress(const CareerProgress& progress);
void UpdateLocalCareerEntries(const CareerEntries& entries);
void PublishLocalVehicle(uint8_t game_slot, uint8_t use_arcade, int16_t sel_car, const uint8_t* vehicle_data);

// Garage handoff: yields city authority before leaving the city so driving peers keep NPC ownership.
void NotifyEnteringGarage();

// Party activity proposals and unanimous voting keyed to membership_rev.
void ProposeActivity(ActivityKind kind, uint8_t city, uint16_t race, std::string_view event_name);
void VoteProposal(uint32_t proposal_id, bool accept);
void CancelProposal();
void ReportActivityResult(uint32_t activity_id, bool finished, bool won, uint8_t rank, bool is_career,
                          uint16_t career_race);
void ReturnToLobby();

// Authoritative race settings and Co-op Career commands (immediately flushed over TCP_NODELAY).
void SetRaceSettings(RaceSettings settings);
RaceSettings GetRaceSettings();
void IssueCareerCommand(CareerCmdKind kind, uint8_t city, uint16_t race, std::string_view event_name);

// The career's races, of all saves. Each is sent when it changes and not with the room, of which it is not small a part.
std::array<CareerEntries, kCapacity> Entries();  // the host has everybody's
void SetShared(const SharedCareer& shared);      // by the host
SharedCareer Shared();
uint32_t SharedRevision();  // another number with each change, 0 before the first

// The lights flashed at a rival whom the host drives, and what comes of it, told by the host
void FlashAt(uint16_t race, uint8_t game_slot);
void SetLead(Lead lead);

// Two-phase synchronized race start barrier API.
void BeginRaceBarrier(uint32_t epoch);
void ReportBarrierReady(uint32_t epoch);
void ClearRaceBarrier();

// Short-lived toast notice shared from src/game to the launcher-styled overlay in src/menu.
void PostNotice(std::string_view title, std::string_view detail, bool positive = true);
struct Notice {
    std::string title, detail;
    bool positive = true;
};
Notice CurrentNotice();  // without a title when there is none

// Race start-line sync barrier UI state (shown in src/menu while waiting for slower PCs to finish loading).
struct WaitStatus {
    bool active = false;
    uint8_t ready = 0;
    uint8_t total = 0;
    uint8_t seconds_left = 0;
    bool launching = false;
};
void SetWaitStatus(const WaitStatus& status);
WaitStatus CurrentWaitStatus();

// Host/peer IPv4 helper for companion UDP channels (NPC replication).
uint32_t HostIpv4();
uint32_t LocalBindIpv4();

}  // namespace party
