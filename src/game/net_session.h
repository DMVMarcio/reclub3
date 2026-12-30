#pragma once
#include <array>
#include <cstdint>

#include "common/net_motion.h"
#include "xdk/hle.h"

// The game's own network session, as the overrides that extend it need it (net_*.cpp).
namespace net_session {

using namespace kernel;

constexpr uint32_t kGameConfig = 0x53F2E0;      // the race or city being played
constexpr uint32_t kGameConfigNext = 0x53F2E4;  // the next one: a load copies it over the other
constexpr uint32_t kGameRules = 0x53F2D4;       // 1 arcade and network, 2 career, 3 menus, 5 garage
constexpr uint32_t kUseArcade = 0x53F2FC;       // byte[8]: the player's car is one of the arcade's
constexpr uint32_t kSelectedCar = 0x53F2FE;     // int16[8]
constexpr uint32_t kCareerMgr = 0x557F0C;  // +0xC the save's career, +0x20 to be saved, +0x24 state, +0x2C the next
constexpr uint32_t kStageMgr = 0x557ED0;   // +4 stage, +8 fading in
constexpr uint32_t kNetManager = 0x557EFC;
constexpr uint32_t kOwnSlot = 0x10, kHostSlot = 0x18;  // of it: the player here, and who hosts
constexpr uint32_t kPlayers = 0x558814;                // +8 player[8], +0x28 how many
constexpr uint32_t kRoadGraph = 0x5587E0;              // the roads that rivals and traffic drive on

// of a game config: a race's city, mode, traffic, pedestrians and rivals, and its players
constexpr uint32_t kCity = 0, kTraffic = 0xC, kPeople = 0x10, kMode = 0x18, kRivals = 0x40, kMaxPlayers = 0x4C;
constexpr uint32_t kIsNetwork = 0x108, kHasRivals = 0x10D, kLocalSlot = 0x3D8, kConfigSize = 0x3E0;
constexpr uint32_t kCars = 0x120, kCarStride = 0x2C;  // a pointer to each player's car config
constexpr uint32_t kCarSize = 0x108;
constexpr uint32_t kSlots = 8;

constexpr uint32_t kCityStage = 2, kStageUnload = 8, kStageLoadCity = 6;  // the stage manager's

bool Online();
bool OpenCity();  // driving around, no race
uint8_t City();   // party::kNoCity for none
uint32_t LocalSlot();
bool Hosting();  // of the game's session, whatever the room says

uint32_t Player(uint32_t slot);  // 0 for none
uint32_t LocalPlayer();

// The computer's cars of a race or of the career's city: a racer, as a player is, with its driver before it
constexpr uint32_t kRivalManager = 0x534074;  // +0 how many, +8 the first
constexpr uint32_t kRivalSize = 0x43C, kRivalRacer = 0xC, kRivalDriver = 0x5C;
uint32_t RivalCount();
uint32_t Rival(uint32_t index);  // 0 for none
void ShowRival(uint32_t index);
uint32_t CarMatrix(uint32_t player);  // 0 while it has no car
bool LocalCar(net_motion::Pose& out);
void PutLocalCar(X86Context& ctx, const net_motion::Pose& pose);  // standing still

// The roads, which the game leaves out in some network races. 0 when they cannot be loaded.
uint32_t LoadRoads(X86Context& ctx);
void LoadNextCity(X86Context& ctx);  // leaves this one for the next config's

// Who plays, and with which car. The game's own ways into a career race or a garage forget it.
struct Session {
    bool valid = false;
    uint32_t max_players = 1, local_slot = 0;
    uint16_t network = 0;  // the two bytes from kIsNetwork
    std::array<std::array<uint8_t, kCarSize>, kSlots> cars{};
    std::array<bool, kSlots> has_car{};
    std::array<uint8_t, kSlots> use_arcade{};
    std::array<int16_t, kSlots> selected{};
};
Session Keep();  // not valid outside a network game
void Restore(uint32_t config, const Session& session);

// A guest matrix on the game's stack for as long as it lives.
class GuestMatrix {
public:
    GuestMatrix(X86Context& ctx, const net_motion::Pose& pose);
    ~GuestMatrix() { ctx_.esp = esp_; }
    GuestMatrix(const GuestMatrix&) = delete;
    GuestMatrix& operator=(const GuestMatrix&) = delete;
    uint32_t Address() const { return address_; }

private:
    X86Context& ctx_;
    uint32_t esp_, address_;
};

net_motion::Vec3 ReadVec(uint32_t va);
void WriteVec(uint32_t va, const net_motion::Vec3& v);
net_motion::Pose ReadPose(uint32_t va);
void WritePose(uint32_t va, const net_motion::Pose& pose);

}  // namespace net_session
