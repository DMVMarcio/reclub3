#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace party_npcs {

constexpr unsigned kMaxTraffic = 24;
constexpr unsigned kMaxPeds = 32;

struct TrafficState {
    uint16_t net_id = 0;
    uint16_t flags = 0;
    std::array<float, 3> pos{};
    std::array<float, 3> forward{};
    float speed = 0.0f;
};

struct PedState {
    uint16_t net_id = 0;
    uint16_t anim = 0;
    std::array<float, 3> pos{};
    float heading = 0.0f;
};

struct Snapshot {
    bool valid = false;
    uint8_t city = 0xFF;
    uint8_t authority = 0xFF;
    uint16_t seq = 0;
    std::vector<TrafficState> traffic;
    std::vector<PedState> peds;
};

// High-frequency player car state sample for smooth Hermite + Slerp remote vehicle sync.
struct CarSample {
    bool valid = false;
    uint8_t game_slot = 0xFF;
    uint8_t party_slot = 0xFF;
    uint16_t seq = 0;
    uint32_t sender_ms = 0;
    uint64_t recv_ms = 0;
    std::array<float, 3> pos{};
    std::array<float, 3> vel{};
    std::array<float, 3> right{};
    std::array<float, 3> up{};
    std::array<float, 3> forward{};
};

// Called once per frame on the game thread: binds/closes the UDP socket as party state changes, receives incoming
// snapshots (and relays when the party host is not the current city authority), and returns the latest remote state.
void Pump();
void PublishAuthority(uint8_t city, const std::vector<TrafficState>& traffic, const std::vector<PedState>& peds);
void PublishLocalCar(uint8_t game_slot, const std::array<float, 3>& pos, const std::array<float, 3>& vel,
                     const std::array<float, 3>& right, const std::array<float, 3>& up,
                     const std::array<float, 3>& forward);
bool LatestRemoteCar(uint8_t game_slot, CarSample& out);
const Snapshot& LatestRemote();
void Reset();

}  // namespace party_npcs
