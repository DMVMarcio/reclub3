#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace party_npcs {

constexpr unsigned kMaxTraffic = 48;
constexpr unsigned kMaxTrafficSlots = 64;
constexpr unsigned kMaxPeds = 32;
constexpr unsigned kMaxBots = 8;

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

// Authoritative AI opponent bot state (sampled directly from host phInertialCS + body matrix).
struct BotState {
    uint8_t bot_index = 0;
    uint8_t flags = 0;      // bit 0: sim hold/lock ([sim + 0x15C] & 1)
    uint8_t reset_gen = 0;  // incremented on host-side respawn/teleport
    float speed = 0.0f;
    std::array<float, 3> pos{};
    std::array<float, 3> vel{};
    std::array<float, 3> ang_vel{};
    std::array<float, 4> quat{0.0f, 0.0f, 0.0f, 1.0f};  // (x, y, z, w)
};

// Atomic batched snapshot of all active race AI bots sent by the party host at 40 Hz.
struct BotSnapshot {
    uint32_t race_epoch = 0;
    uint16_t seq = 0;
    uint32_t sender_ms = 0;
    uint64_t recv_ms = 0;
    uint8_t city = 0xFF;
    std::vector<BotState> bots;
};

// Authoritative traffic vehicle state (sampled from host TrafficMgr slots at 30 Hz).
struct TrafficCarState {
    uint8_t slot_idx = 0;      // host slot index in TrafficMgr array
    uint8_t model_idx = 0;     // index in [TrafficMgr + 0x30] model table
    uint8_t color_packed = 0;  // low nibble: [car+0x16C], high nibble: [car+0x16E]
    uint8_t reset_gen = 0;     // incremented on respawn / model change / teleport
    uint16_t lane_idx = 0;     // road lane index in [0x5587E0]+0x3C
    uint8_t flags = 0;         // bit 0: hit-physics active ([car+0x13C] != 0)
    float speed = 0.0f;
    std::array<float, 3> pos{};
    std::array<float, 3> vel{};
    std::array<float, 4> quat{0.0f, 0.0f, 0.0f, 1.0f};  // (x, y, z, w)
};

// Atomic batched snapshot of all active traffic vehicles sent by the party host at 30 Hz.
struct TrafficSnapshot {
    uint32_t traffic_epoch = 0;
    uint16_t seq = 0;
    uint32_t sender_ms = 0;
    uint64_t recv_ms = 0;
    uint8_t city = 0xFF;
    std::vector<TrafficCarState> cars;
};

// Called once per frame on the game thread: binds/closes the UDP socket as party state changes, receives incoming
// snapshots (and relays when the party host is not the current city authority), and returns the latest remote state.
void Pump();
void PublishAuthority(uint8_t city, const std::vector<TrafficState>& traffic, const std::vector<PedState>& peds);
void PublishLocalCar(uint8_t game_slot, const std::array<float, 3>& pos, const std::array<float, 3>& vel,
                     const std::array<float, 3>& right, const std::array<float, 3>& up,
                     const std::array<float, 3>& forward);
void PublishBots(uint32_t race_epoch, uint8_t city, const std::vector<BotState>& bots);
void DrainBotSnapshots(std::vector<BotSnapshot>& out);
void PublishTraffic(uint32_t traffic_epoch, uint8_t city, const std::vector<TrafficCarState>& cars);
void DrainTrafficSnapshots(std::vector<TrafficSnapshot>& out);
void ClearTrafficState();
void ClearRaceState();
bool LatestRemoteCar(uint8_t game_slot, CarSample& out);
const Snapshot& LatestRemote();
void Reset();

}  // namespace party_npcs
