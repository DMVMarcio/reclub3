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

// Called once per frame on the game thread: binds/closes the UDP socket as party state changes, receives incoming
// snapshots (and relays when the party host is not the current city authority), and returns the latest remote state.
void Pump();
void PublishAuthority(uint8_t city, const std::vector<TrafficState>& traffic, const std::vector<PedState>& peds);
const Snapshot& LatestRemote();
void Reset();

}  // namespace party_npcs
