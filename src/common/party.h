#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace party {

constexpr unsigned kCapacity = 4;
constexpr uint16_t kPort = 31030;
constexpr uint16_t kNpcPort = 31031;
constexpr uint8_t kNoSlot = 0xFF;
constexpr uint8_t kNoCity = 0xFF;

enum class Presence : uint8_t { Empty, Menu, Loading, Driving, Paused, Garage };

enum class State : uint8_t {
    Idle,
    Starting,
    Hosting,
    Joined,
    InvalidAddress,
    ListenFailed,
    ConnectionFailed,
    Disconnected
};

enum class ActivityKind : uint8_t { None, Cruise, CareerRace, ArcadeRace, ArcadeCruise, ChangeCity };

enum class Vote : uint8_t { Pending, Accepted, Declined };

struct Member {
    Presence presence = Presence::Empty;
    uint8_t city = kNoCity;
    uint8_t rules = 0;
    uint8_t flags = 0;  // bit 0: return-to-cruise pending, bit 1: reward eligible
    uint32_t ipv4 = 0;  // network byte order, host-observed peer IPv4
    std::array<float, 3> pos{};
    std::array<char, 24> name{};
};

struct Proposal {
    uint32_t id = 0;
    uint32_t membership_rev = 0;
    uint8_t proposer = kNoSlot;
    ActivityKind kind = ActivityKind::None;
    uint8_t city = kNoCity;
    uint32_t event_id = 0;
    std::array<char, 48> event_name{};
    std::array<Vote, kCapacity> votes{};
    bool active = false;
    bool committed = false;
};

struct ActiveActivity {
    uint32_t id = 0;
    ActivityKind kind = ActivityKind::None;
    uint8_t city = kNoCity;
    uint32_t event_id = 0;
    std::array<char, 48> event_name{};
    bool return_to_city = false;
    bool completed = false;
    bool party_won = false;
    uint8_t winner_slot = kNoSlot;
    uint32_t reward_cash = 0;
};

struct Options {
    bool street_garage = true;
    bool shared_npcs = true;
    uint8_t traffic_cap = 8;
    uint8_t ped_cap = 12;
};

struct RaceSettings {
    uint8_t traffic = 4;    // 0=None, 1=Low, 2=Medium, 3=High, 4=Default
    uint8_t peds = 0;       // 0=None, 4=Default
    uint8_t opponents = 0;  // 0..5 AI bots
};

struct Room {
    State state = State::Idle;
    std::array<Presence, kCapacity> players{};
    std::array<Member, kCapacity> members{};
    unsigned local = 0;
    uint32_t membership_rev = 0;
    uint32_t lobby_seq = 0;
    uint8_t city_authority = kNoSlot;
    Proposal proposal{};
    ActiveActivity activity{};
    RaceSettings race_settings{};
};

// The control connection lives independently of the guest image and its race lobby.
void Host(std::string_view local_ipv4);
void Join(std::string_view host_ipv4);
void Leave();
Room Snapshot();
bool Active();
bool IsCityAuthority();

// Local presence and world telemetry reported from the game loop.
void Seen(Presence presence);
void UpdateLocal(Presence presence, uint8_t city, uint8_t rules, const std::array<float, 3>& pos,
                 std::string_view profile_name);

// Garage handoff: yields city authority before leaving the city so driving peers keep NPC ownership.
void NotifyEnteringGarage();
void NotifyExitingGarage();

// Party activity proposals and unanimous voting keyed to membership_rev.
void ProposeActivity(ActivityKind kind, uint8_t city, uint32_t event_id, std::string_view event_name);
void VoteProposal(uint32_t proposal_id, bool accept);
void CancelProposal();
void ReportActivityResult(uint32_t activity_id, bool finished, bool won, uint8_t rank);
void ReturnToCity();
void ReturnToLobby();
void SetRaceSettings(RaceSettings settings);
RaceSettings GetRaceSettings();

// Short-lived toast notice shared from src/game to the launcher-styled overlay in src/menu.
void PostNotice(std::string_view title, std::string_view detail, bool positive = true);
bool CurrentNotice(std::array<char, 64>& title, std::array<char, 128>& detail, bool& positive);

// Race start-line sync barrier state (shown in src/menu while waiting for slower PCs to finish loading).
struct WaitStatus {
    bool active = false;
    uint8_t ready = 0;
    uint8_t total = 0;
    uint8_t seconds_left = 0;
};
void SetWaitStatus(const WaitStatus& status);
WaitStatus CurrentWaitStatus();

// Configurable multiplayer options (toggled in F10 > Party).
Options GetOptions();
void SetOptions(const Options& options);

// Host/peer IPv4 helper for companion UDP channels (NPC replication).
uint32_t HostIpv4();
uint32_t LocalBindIpv4();

}  // namespace party
