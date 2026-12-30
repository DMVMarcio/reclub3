#pragma once
#include <cstdint>
#include <vector>

#include "common/net_motion.h"

// Where the cars are, sent to the others of the room many times a second (UDP, beside the room's own connection): each
// player's own, the rivals' from the room's host, and the traffic's from whoever drives in the city first
// (party::Room::city_authority). Everything goes through the host. Pedestrians are each computer's own.
namespace party_npcs {

constexpr unsigned kMaxTraffic = 48;       // cars in one snapshot
constexpr unsigned kMaxTrafficSlots = 64;  // of the game's array
constexpr unsigned kMaxBots = 8;
constexpr unsigned kMaxPlayers = 8;
constexpr unsigned kMaxKnocked = 16;

struct Packet {
    uint32_t epoch = 0;  // a new one when the slots mean other cars
    uint16_t seq = 0;
    uint32_t sent_ms = 0;
    uint64_t received_ms = 0;
    uint8_t city = 0xFF;
};

struct PlayerCar {
    uint16_t seq = 0;
    uint32_t sent_ms = 0;
    uint64_t received_ms = 0;
    net_motion::Pose pose{};
    net_motion::Vec3 vel{};
};

struct Bot {
    uint8_t index = 0;
    net_motion::Sample at{};  // flags, bit 0: held on the start line, bit 1: not shown yet
};
struct Bots : Packet {
    uint16_t set = 0;  // which rivals they are, in the career's city
    std::vector<Bot> bots;
};

struct TrafficCar {
    uint8_t slot = 0;
    uint8_t model = 0;  // in the city's own table
    uint8_t paint = 0;  // the two bytes of it, four bits each
    uint8_t lamps = 0;  // the game's flags for them
    uint16_t lane = 0;
    net_motion::Sample at{};  // flags, bit 0: thrown about by a hit
};
struct Traffic : Packet {
    std::vector<TrafficCar> cars;
};

// A car of the traffic that a player has run into. Whoever hits it has the crash, and tells whoever runs the traffic.
struct Knocked {
    uint8_t slot = 0;
    net_motion::Sample at{};  // flags, bit 0: it lies still
};
struct Knocks : Packet {  // the epoch is that of the traffic
    uint8_t from = 0;     // of the room
    std::vector<Knocked> cars;
};

void Pump();  // each frame: takes in what came, and passes on what is for others

void SendPlayer(uint8_t game_slot, const net_motion::Pose& pose, const net_motion::Vec3& vel);
void SendBots(uint32_t epoch, uint8_t city, uint16_t set, const std::vector<Bot>& bots);
void SendTraffic(uint32_t epoch, uint8_t city, const std::vector<TrafficCar>& cars);
void SendKnocks(uint32_t epoch, uint8_t city, const std::vector<Knocked>& cars);

bool LatestPlayer(uint8_t game_slot, PlayerCar& out);  // false for one that has gone quiet
std::vector<Bots> TakeBots();                          // since the last call
std::vector<Traffic> TakeTraffic();
std::vector<Knocks> TakeKnocks();

void ForgetRace();
void ForgetTraffic();

}  // namespace party_npcs
