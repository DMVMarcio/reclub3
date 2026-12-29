#include "common/party_npcs.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#include "app/app.h"
#include "common/party.h"
#include "core/log.h"

namespace party_npcs {
namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr std::array<uint8_t, 4> kMagic{'M', 'C', 'N', 1};
constexpr std::array<uint8_t, 4> kCarMagic{'M', 'C', 'V', 1};
constexpr std::array<uint8_t, 4> kBotMagic{'M', 'C', 'B', 1};
constexpr std::array<uint8_t, 4> kTrafficMagic{'M', 'C', 'T', 2};
constexpr unsigned kTrafficChunkMaxCars = 28;  // 18 + 28*36 = 1026 bytes (< 1200 MTU)
constexpr auto kSendInterval = 66ms;           // ~15 Hz authoritative NPC snapshots
constexpr auto kCarSendInterval = 25ms;        // 40 Hz high-rate player car snapshots
constexpr auto kBotSendInterval = 25ms;        // 40 Hz atomic batched AI bot snapshots
constexpr auto kTrafficSendInterval = 33ms;    // 30 Hz atomic batched traffic snapshots
constexpr auto kHeartbeatInterval = 250ms;
constexpr auto kStaleAfter = 3s;
constexpr unsigned kMaxGameSlots = 8;  // 0..7 human players; AI bots use MCB1 batched packets
constexpr size_t kMaxPendingBotSnapshots = 32;
constexpr size_t kMaxPendingTrafficSnapshots = 24;

#pragma pack(push, 1)
struct PacketHeader {
    std::array<uint8_t, 4> magic;
    uint8_t city;
    uint8_t authority;
    uint16_t seq;
    uint8_t traffic_count;
    uint8_t ped_count;
};

struct WireTraffic {
    uint16_t net_id;
    uint16_t flags;
    float pos[3];
    float forward[3];
    float speed;
};

struct WirePed {
    uint16_t net_id;
    uint16_t anim;
    float pos[3];
    float heading;
};

struct WireCar {
    std::array<uint8_t, 4> magic;
    uint8_t game_slot;
    uint8_t party_slot;
    uint16_t seq;
    uint32_t sender_ms;
    float pos[3];
    float vel[3];
    float right[3];
    float up[3];
    float forward[3];
};

struct WireBotHeader {
    std::array<uint8_t, 4> magic;
    uint32_t race_epoch;
    uint16_t seq;
    uint32_t sender_ms;
    uint8_t city;
    uint8_t bot_count;
};

struct WireBotState {
    uint8_t bot_index;
    uint8_t flags;
    uint8_t reset_gen;
    uint8_t reserved;
    float pos[3];
    float vel[3];
    float ang_vel[3];
    float quat[4];
    float speed;
};

struct WireTrafficHeader {
    std::array<uint8_t, 4> magic;
    uint32_t traffic_epoch;
    uint16_t seq;
    uint32_t sender_ms;
    uint8_t city;
    uint8_t car_count;
    uint8_t chunk_idx;
    uint8_t chunk_count;
};

struct WireTrafficCar {
    uint8_t slot_idx;
    uint8_t model_idx;
    uint8_t color_packed;
    uint8_t reset_gen;
    uint16_t lane_idx;
    uint8_t flags;
    uint8_t reserved;
    float pos[3];
    int16_t vel_cm[3];
    int16_t quat_snorm[4];
    int16_t speed_cm;
};
#pragma pack(pop)

SOCKET g_sock = INVALID_SOCKET;
bool g_wsa_ready = false;
uint16_t g_seq = 0;
uint16_t g_bot_seq = 0;
uint16_t g_traffic_seq = 0;
std::array<uint16_t, kMaxGameSlots> g_car_seq{};
Clock::time_point g_last_send{};
Clock::time_point g_last_bot_send{};
Clock::time_point g_last_traffic_send{};
std::array<Clock::time_point, kMaxGameSlots> g_last_car_send{};
Clock::time_point g_last_heartbeat{};
Clock::time_point g_last_recv{};
Snapshot g_remote{};
std::array<CarSample, kMaxGameSlots> g_remote_cars{};
std::vector<BotSnapshot> g_pending_bots;
struct TrafficChunkAssembly {
    bool active = false;
    uint32_t epoch = 0;
    uint16_t seq = 0;
    uint32_t sender_ms = 0;
    uint8_t city = 0xFF;
    uint8_t chunk_count = 0;
    uint8_t received_mask = 0;
    std::vector<TrafficCarState> cars;
};

TrafficChunkAssembly g_traffic_asm{};
std::vector<TrafficSnapshot> g_pending_traffic;
std::array<sockaddr_in, party::kCapacity> g_peer_endpoints{};

int16_t PackCm(float meters_per_sec) {
    if (!std::isfinite(meters_per_sec)) return 0;
    return int16_t(std::clamp(std::lround(meters_per_sec * 100.0f), -32767l, 32767l));
}

int16_t PackSnorm16(float v) {
    if (!std::isfinite(v)) return 0;
    return int16_t(std::clamp(std::lround(v * 32767.0f), -32767l, 32767l));
}

uint64_t SteadyMs() {
    using namespace std::chrono;
    return uint64_t(duration_cast<milliseconds>(Clock::now().time_since_epoch()).count());
}

void CloseSocket() {
    if (g_sock != INVALID_SOCKET) {
        closesocket(g_sock);
        g_sock = INVALID_SOCKET;
    }
}

bool EnsureSocket() {
    if (g_sock != INVALID_SOCKET) return true;
    if (!g_wsa_ready) {
        WSADATA wsa{};
        g_wsa_ready = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
        if (!g_wsa_ready) return false;
    }
    SOCKET s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return false;
    u_long nonblock = 1;
    ioctlsocket(s, FIONBIO, &nonblock);

    sockaddr_in bind_addr{};
    bind_addr.sin_family = AF_INET;
    bind_addr.sin_port = htons(party::kNpcPort);
    const uint32_t local_bind = party::LocalBindIpv4();
    const int inst = app::Instance();
    if (local_bind)
        bind_addr.sin_addr.s_addr = local_bind;
    else if (inst > 0)
        bind_addr.sin_addr.s_addr = htonl(0x7F000000u | uint32_t(inst));
    else
        bind_addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(s, reinterpret_cast<const sockaddr*>(&bind_addr), sizeof(bind_addr)) != 0) {
        // Fallback to ephemeral port on guests if port 31031 is occupied on the same PC.
        bind_addr.sin_port = 0;
        if (bind(s, reinterpret_cast<const sockaddr*>(&bind_addr), sizeof(bind_addr)) != 0) {
            closesocket(s);
            return false;
        }
    }
    g_sock = s;
    LOGI("party_npcs: UDP socket ready on port %u", unsigned(party::kNpcPort));
    return true;
}

void SendTo(const uint8_t* data, size_t len, const sockaddr_in& to) {
    if (g_sock == INVALID_SOCKET || !to.sin_addr.s_addr) return;
    ::sendto(g_sock, reinterpret_cast<const char*>(data), int(len), 0, reinterpret_cast<const sockaddr*>(&to),
             sizeof(to));
}

void SendToSlot(const uint8_t* data, size_t len, unsigned slot, uint32_t fallback_ipv4) {
    if (slot < party::kCapacity && g_peer_endpoints[slot].sin_addr.s_addr) {
        SendTo(data, len, g_peer_endpoints[slot]);
        return;
    }
    if (!fallback_ipv4) return;
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(party::kNpcPort);
    to.sin_addr.s_addr = fallback_ipv4;
    SendTo(data, len, to);
}

bool ParseBotPacket(const uint8_t* buf, size_t len, BotSnapshot& out) {
    if (len < sizeof(WireBotHeader)) return false;
    WireBotHeader hdr{};
    std::memcpy(&hdr, buf, sizeof(hdr));
    if (hdr.magic != kBotMagic) return false;
    if (hdr.bot_count > kMaxBots) return false;
    const size_t expected = sizeof(WireBotHeader) + hdr.bot_count * sizeof(WireBotState);
    if (len != expected) return false;

    out.race_epoch = hdr.race_epoch;
    out.seq = hdr.seq;
    out.sender_ms = hdr.sender_ms;
    out.recv_ms = SteadyMs();
    out.city = hdr.city;
    out.bots.resize(hdr.bot_count);

    size_t off = sizeof(WireBotHeader);
    for (unsigned i = 0; i < hdr.bot_count; ++i) {
        WireBotState wb{};
        std::memcpy(&wb, buf + off, sizeof(wb));
        off += sizeof(wb);
        out.bots[i] = {
            .bot_index = wb.bot_index,
            .flags = wb.flags,
            .reset_gen = wb.reset_gen,
            .speed = wb.speed,
            .pos = {wb.pos[0], wb.pos[1], wb.pos[2]},
            .vel = {wb.vel[0], wb.vel[1], wb.vel[2]},
            .ang_vel = {wb.ang_vel[0], wb.ang_vel[1], wb.ang_vel[2]},
            .quat = {wb.quat[0], wb.quat[1], wb.quat[2], wb.quat[3]},
        };
    }
    return true;
}

bool ParseTrafficChunk(const uint8_t* buf, size_t len, TrafficSnapshot& out_complete) {
    if (len < sizeof(WireTrafficHeader)) return false;
    WireTrafficHeader hdr{};
    std::memcpy(&hdr, buf, sizeof(hdr));
    if (hdr.magic != kTrafficMagic) return false;
    if (hdr.car_count > kTrafficChunkMaxCars || hdr.chunk_count == 0 || hdr.chunk_count > 4 ||
        hdr.chunk_idx >= hdr.chunk_count) {
        return false;
    }
    const size_t expected = sizeof(WireTrafficHeader) + hdr.car_count * sizeof(WireTrafficCar);
    if (len != expected) return false;

    auto decode_cars = [&](std::vector<TrafficCarState>& dst) {
        size_t off = sizeof(WireTrafficHeader);
        for (unsigned i = 0; i < hdr.car_count; ++i) {
            WireTrafficCar wc{};
            std::memcpy(&wc, buf + off, sizeof(wc));
            off += sizeof(wc);
            dst.push_back({
                .slot_idx = wc.slot_idx,
                .model_idx = wc.model_idx,
                .color_packed = wc.color_packed,
                .reset_gen = wc.reset_gen,
                .lane_idx = wc.lane_idx,
                .flags = wc.flags,
                .speed = float(wc.speed_cm) * 0.01f,
                .pos = {wc.pos[0], wc.pos[1], wc.pos[2]},
                .vel = {float(wc.vel_cm[0]) * 0.01f, float(wc.vel_cm[1]) * 0.01f, float(wc.vel_cm[2]) * 0.01f},
                .quat = {float(wc.quat_snorm[0]) / 32767.0f, float(wc.quat_snorm[1]) / 32767.0f,
                         float(wc.quat_snorm[2]) / 32767.0f, float(wc.quat_snorm[3]) / 32767.0f},
            });
        }
    };

    if (hdr.chunk_count == 1) {
        out_complete.traffic_epoch = hdr.traffic_epoch;
        out_complete.seq = hdr.seq;
        out_complete.sender_ms = hdr.sender_ms;
        out_complete.recv_ms = SteadyMs();
        out_complete.city = hdr.city;
        out_complete.cars.clear();
        out_complete.cars.reserve(hdr.car_count);
        decode_cars(out_complete.cars);
        return true;
    }

    // Reassemble multi-chunk snapshot atomically by (epoch, seq).
    if (!g_traffic_asm.active || g_traffic_asm.epoch != hdr.traffic_epoch || g_traffic_asm.seq != hdr.seq) {
        g_traffic_asm = {};
        g_traffic_asm.active = true;
        g_traffic_asm.epoch = hdr.traffic_epoch;
        g_traffic_asm.seq = hdr.seq;
        g_traffic_asm.sender_ms = hdr.sender_ms;
        g_traffic_asm.city = hdr.city;
        g_traffic_asm.chunk_count = hdr.chunk_count;
        g_traffic_asm.cars.reserve(kMaxTraffic);
    }
    const uint8_t bit = uint8_t(1u << hdr.chunk_idx);
    if ((g_traffic_asm.received_mask & bit) == 0) {
        g_traffic_asm.received_mask |= bit;
        decode_cars(g_traffic_asm.cars);
    }
    const uint8_t want_mask = uint8_t((1u << g_traffic_asm.chunk_count) - 1u);
    if (g_traffic_asm.received_mask != want_mask) return false;

    out_complete.traffic_epoch = g_traffic_asm.epoch;
    out_complete.seq = g_traffic_asm.seq;
    out_complete.sender_ms = g_traffic_asm.sender_ms;
    out_complete.recv_ms = SteadyMs();
    out_complete.city = g_traffic_asm.city;
    out_complete.cars.swap(g_traffic_asm.cars);
    g_traffic_asm = {};
    return true;
}

bool ParsePacket(const uint8_t* buf, size_t len, Snapshot& out) {
    if (len < sizeof(PacketHeader)) return false;
    PacketHeader hdr{};
    std::memcpy(&hdr, buf, sizeof(hdr));
    if (hdr.magic != kMagic) return false;
    if (hdr.traffic_count > kMaxTraffic || hdr.ped_count > kMaxPeds) return false;
    const size_t expected =
        sizeof(PacketHeader) + hdr.traffic_count * sizeof(WireTraffic) + hdr.ped_count * sizeof(WirePed);
    if (len != expected) return false;

    out.valid = true;
    out.city = hdr.city;
    out.authority = hdr.authority;
    out.seq = hdr.seq;
    out.traffic.resize(hdr.traffic_count);
    out.peds.resize(hdr.ped_count);

    size_t off = sizeof(PacketHeader);
    for (unsigned i = 0; i < hdr.traffic_count; ++i) {
        WireTraffic wt{};
        std::memcpy(&wt, buf + off, sizeof(wt));
        off += sizeof(wt);
        out.traffic[i] = {.net_id = wt.net_id,
                          .flags = wt.flags,
                          .pos = {wt.pos[0], wt.pos[1], wt.pos[2]},
                          .forward = {wt.forward[0], wt.forward[1], wt.forward[2]},
                          .speed = wt.speed};
    }
    for (unsigned i = 0; i < hdr.ped_count; ++i) {
        WirePed wp{};
        std::memcpy(&wp, buf + off, sizeof(wp));
        off += sizeof(wp);
        out.peds[i] = {
            .net_id = wp.net_id, .anim = wp.anim, .pos = {wp.pos[0], wp.pos[1], wp.pos[2]}, .heading = wp.heading};
    }
    return true;
}

}  // namespace

void Pump() {
    if (!party::Active()) {
        Reset();
        return;
    }
    if (!EnsureSocket()) return;

    const party::Room room = party::Snapshot();
    const auto now = Clock::now();
    // Guests send a tiny periodic hello so the host learns their exact UDP endpoint (NAT / loopback safe).
    if (room.state == party::State::Joined && room.local < party::kCapacity &&
        now - g_last_heartbeat >= kHeartbeatInterval) {
        g_last_heartbeat = now;
        PacketHeader hello{kMagic, party::kNoCity, uint8_t(room.local), 0, 0, 0};
        sockaddr_in host{};
        host.sin_family = AF_INET;
        host.sin_port = htons(party::kNpcPort);
        host.sin_addr.s_addr = party::HostIpv4();
        SendTo(reinterpret_cast<const uint8_t*>(&hello), sizeof(hello), host);
    }

    uint8_t buf[2048];
    for (;;) {
        sockaddr_in src{};
        int src_len = sizeof(src);
        const int n = ::recvfrom(g_sock, reinterpret_cast<char*>(buf), sizeof(buf), 0,
                                 reinterpret_cast<sockaddr*>(&src), &src_len);
        if (n <= 0) break;

        if (size_t(n) == sizeof(WireCar) && std::memcmp(buf, kCarMagic.data(), 4) == 0) {
            WireCar wc{};
            std::memcpy(&wc, buf, sizeof(wc));
            if (room.state == party::State::Hosting && wc.party_slot > 0 && wc.party_slot < party::kCapacity)
                g_peer_endpoints[wc.party_slot] = src;
            if (wc.party_slot != room.local && wc.game_slot < kMaxGameSlots) {
                CarSample& dst = g_remote_cars[wc.game_slot];
                dst.valid = true;
                dst.game_slot = wc.game_slot;
                dst.party_slot = wc.party_slot;
                dst.seq = wc.seq;
                dst.sender_ms = wc.sender_ms;
                dst.recv_ms = SteadyMs();
                dst.pos = {wc.pos[0], wc.pos[1], wc.pos[2]};
                dst.vel = {wc.vel[0], wc.vel[1], wc.vel[2]};
                dst.right = {wc.right[0], wc.right[1], wc.right[2]};
                dst.up = {wc.up[0], wc.up[1], wc.up[2]};
                dst.forward = {wc.forward[0], wc.forward[1], wc.forward[2]};
            }
            if (room.state == party::State::Hosting && wc.party_slot != 0) {
                for (unsigned i = 1; i < party::kCapacity; ++i) {
                    if (i == wc.party_slot || room.members[i].presence == party::Presence::Empty) continue;
                    SendToSlot(buf, size_t(n), i, room.members[i].ipv4);
                }
            }
            continue;
        }

        if (size_t(n) >= sizeof(WireBotHeader) && std::memcmp(buf, kBotMagic.data(), 4) == 0) {
            // Only guests consume authoritative host bot snapshots.
            if (room.state == party::State::Joined) {
                BotSnapshot snap{};
                if (ParseBotPacket(buf, size_t(n), snap)) {
                    if (g_pending_bots.size() >= kMaxPendingBotSnapshots) {
                        g_pending_bots.erase(g_pending_bots.begin());
                    }
                    g_pending_bots.push_back(std::move(snap));
                }
            }
            continue;
        }

        if (size_t(n) >= sizeof(WireTrafficHeader) && std::memcmp(buf, kTrafficMagic.data(), 4) == 0) {
            // Only guests consume authoritative host traffic snapshots.
            if (room.state == party::State::Joined) {
                TrafficSnapshot snap{};
                if (ParseTrafficChunk(buf, size_t(n), snap)) {
                    if (g_pending_traffic.size() >= kMaxPendingTrafficSnapshots) {
                        g_pending_traffic.erase(g_pending_traffic.begin());
                    }
                    g_pending_traffic.push_back(std::move(snap));
                }
            }
            continue;
        }

        Snapshot parsed{};
        if (!ParsePacket(buf, size_t(n), parsed)) continue;
        if (room.state == party::State::Hosting && parsed.authority > 0 && parsed.authority < party::kCapacity)
            g_peer_endpoints[parsed.authority] = src;
        // Heartbeats carry kNoCity and only register the peer's UDP endpoint.
        if (parsed.city == party::kNoCity) continue;
        if (parsed.authority == room.local) continue;
        g_remote = std::move(parsed);
        g_last_recv = now;

        // If we are the party host (slot 0) and a driving guest is the current city authority (e.g. while host is in
        // the garage), relay the authority's snapshot to every other connected peer.
        if (room.state == party::State::Hosting && g_remote.authority != 0) {
            for (unsigned i = 1; i < party::kCapacity; ++i) {
                if (i == g_remote.authority || room.members[i].presence == party::Presence::Empty) continue;
                SendToSlot(buf, size_t(n), i, room.members[i].ipv4);
            }
        }
    }

    if (g_remote.valid && now - g_last_recv > kStaleAfter) g_remote.valid = false;
}

void PublishAuthority(uint8_t city, const std::vector<TrafficState>& traffic, const std::vector<PedState>& peds) {
    if (!party::IsCityAuthority() || !party::GetOptions().shared_npcs) return;
    if (!EnsureSocket()) return;

    const auto now = Clock::now();
    if (now - g_last_send < kSendInterval) return;
    g_last_send = now;

    const party::Room room = party::Snapshot();
    const party::Options opts = party::GetOptions();
    const uint8_t tc = uint8_t(std::min<size_t>({traffic.size(), size_t(opts.traffic_cap), size_t(kMaxTraffic)}));
    const uint8_t pc = uint8_t(std::min<size_t>({peds.size(), size_t(opts.ped_cap), size_t(kMaxPeds)}));

    PacketHeader hdr{kMagic, city, uint8_t(room.local), ++g_seq, tc, pc};
    std::vector<uint8_t> pkt(sizeof(hdr) + tc * sizeof(WireTraffic) + pc * sizeof(WirePed));
    std::memcpy(pkt.data(), &hdr, sizeof(hdr));

    size_t off = sizeof(hdr);
    for (unsigned i = 0; i < tc; ++i) {
        WireTraffic wt{traffic[i].net_id,
                       traffic[i].flags,
                       {traffic[i].pos[0], traffic[i].pos[1], traffic[i].pos[2]},
                       {traffic[i].forward[0], traffic[i].forward[1], traffic[i].forward[2]},
                       traffic[i].speed};
        std::memcpy(pkt.data() + off, &wt, sizeof(wt));
        off += sizeof(wt);
    }
    for (unsigned i = 0; i < pc; ++i) {
        WirePed wp{peds[i].net_id, peds[i].anim, {peds[i].pos[0], peds[i].pos[1], peds[i].pos[2]}, peds[i].heading};
        std::memcpy(pkt.data() + off, &wp, sizeof(wp));
        off += sizeof(wp);
    }

    if (room.state == party::State::Hosting) {
        for (unsigned i = 1; i < party::kCapacity; ++i) {
            if (room.members[i].presence == party::Presence::Empty) continue;
            SendToSlot(pkt.data(), pkt.size(), i, room.members[i].ipv4);
        }
    } else if (room.state == party::State::Joined) {
        sockaddr_in host{};
        host.sin_family = AF_INET;
        host.sin_port = htons(party::kNpcPort);
        host.sin_addr.s_addr = party::HostIpv4();
        SendTo(pkt.data(), pkt.size(), host);
    }
}

void PublishLocalCar(uint8_t game_slot, const std::array<float, 3>& pos, const std::array<float, 3>& vel,
                     const std::array<float, 3>& right, const std::array<float, 3>& up,
                     const std::array<float, 3>& forward) {
    if (!party::Active() || game_slot >= kMaxGameSlots) return;
    if (!EnsureSocket()) return;

    const auto now = Clock::now();
    if (now - g_last_car_send[game_slot] < kCarSendInterval) return;
    g_last_car_send[game_slot] = now;

    const party::Room room = party::Snapshot();
    WireCar wc{};
    wc.magic = kCarMagic;
    wc.game_slot = game_slot;
    wc.party_slot = uint8_t(room.local);
    wc.seq = ++g_car_seq[game_slot];
    wc.sender_ms = uint32_t(SteadyMs());
    for (int i = 0; i < 3; ++i) {
        wc.pos[i] = pos[size_t(i)];
        wc.vel[i] = vel[size_t(i)];
        wc.right[i] = right[size_t(i)];
        wc.up[i] = up[size_t(i)];
        wc.forward[i] = forward[size_t(i)];
    }

    const auto* raw = reinterpret_cast<const uint8_t*>(&wc);
    if (room.state == party::State::Hosting) {
        for (unsigned i = 1; i < party::kCapacity; ++i) {
            if (room.members[i].presence == party::Presence::Empty) continue;
            SendToSlot(raw, sizeof(wc), i, room.members[i].ipv4);
        }
    } else if (room.state == party::State::Joined) {
        sockaddr_in host{};
        host.sin_family = AF_INET;
        host.sin_port = htons(party::kNpcPort);
        host.sin_addr.s_addr = party::HostIpv4();
        SendTo(raw, sizeof(wc), host);
    }
}

void PublishBots(uint32_t race_epoch, uint8_t city, const std::vector<BotState>& bots) {
    if (!party::Active() || bots.empty()) return;
    const party::Room room = party::Snapshot();
    if (room.state != party::State::Hosting) return;
    if (!EnsureSocket()) return;

    const auto now = Clock::now();
    if (now - g_last_bot_send < kBotSendInterval) return;
    g_last_bot_send = now;

    const uint8_t count = uint8_t(std::min<size_t>(bots.size(), size_t(kMaxBots)));
    WireBotHeader hdr{kBotMagic, race_epoch, ++g_bot_seq, uint32_t(SteadyMs()), city, count};
    std::vector<uint8_t> pkt(sizeof(hdr) + count * sizeof(WireBotState));
    std::memcpy(pkt.data(), &hdr, sizeof(hdr));

    size_t off = sizeof(hdr);
    for (unsigned i = 0; i < count; ++i) {
        const BotState& b = bots[i];
        WireBotState wb{};
        wb.bot_index = b.bot_index;
        wb.flags = b.flags;
        wb.reset_gen = b.reset_gen;
        wb.reserved = 0;
        for (int k = 0; k < 3; ++k) {
            wb.pos[k] = b.pos[size_t(k)];
            wb.vel[k] = b.vel[size_t(k)];
            wb.ang_vel[k] = b.ang_vel[size_t(k)];
        }
        for (int k = 0; k < 4; ++k) wb.quat[k] = b.quat[size_t(k)];
        wb.speed = b.speed;
        std::memcpy(pkt.data() + off, &wb, sizeof(wb));
        off += sizeof(wb);
    }

    for (unsigned i = 1; i < party::kCapacity; ++i) {
        if (room.members[i].presence == party::Presence::Empty) continue;
        SendToSlot(pkt.data(), pkt.size(), i, room.members[i].ipv4);
    }
}

void DrainBotSnapshots(std::vector<BotSnapshot>& out) {
    out.clear();
    if (g_pending_bots.empty()) return;
    out.swap(g_pending_bots);
}

void PublishTraffic(uint32_t traffic_epoch, uint8_t city, const std::vector<TrafficCarState>& cars) {
    if (!party::Active() || !party::GetOptions().shared_npcs) return;
    const party::Room room = party::Snapshot();
    if (room.state != party::State::Hosting) return;
    if (!EnsureSocket()) return;

    const auto now = Clock::now();
    if (now - g_last_traffic_send < kTrafficSendInterval) return;
    g_last_traffic_send = now;

    const size_t total = std::min<size_t>(cars.size(), size_t(kMaxTraffic));
    const uint16_t seq = ++g_traffic_seq;
    const uint32_t sender_ms = uint32_t(SteadyMs());
    const uint8_t chunk_count = uint8_t(std::max<size_t>(1, (total + kTrafficChunkMaxCars - 1) / kTrafficChunkMaxCars));

    for (uint8_t chunk_idx = 0; chunk_idx < chunk_count; ++chunk_idx) {
        const size_t begin = size_t(chunk_idx) * kTrafficChunkMaxCars;
        const uint8_t count = uint8_t(std::min<size_t>(kTrafficChunkMaxCars, total > begin ? total - begin : 0));
        WireTrafficHeader hdr{kTrafficMagic, traffic_epoch, seq, sender_ms, city, count, chunk_idx, chunk_count};
        std::vector<uint8_t> pkt(sizeof(hdr) + count * sizeof(WireTrafficCar));
        std::memcpy(pkt.data(), &hdr, sizeof(hdr));

        size_t off = sizeof(hdr);
        for (unsigned i = 0; i < count; ++i) {
            const TrafficCarState& c = cars[begin + i];
            WireTrafficCar wc{};
            wc.slot_idx = c.slot_idx;
            wc.model_idx = c.model_idx;
            wc.color_packed = c.color_packed;
            wc.reset_gen = c.reset_gen;
            wc.lane_idx = c.lane_idx;
            wc.flags = c.flags;
            wc.reserved = 0;
            for (int k = 0; k < 3; ++k) {
                wc.pos[k] = c.pos[size_t(k)];
                wc.vel_cm[k] = PackCm(c.vel[size_t(k)]);
            }
            for (int k = 0; k < 4; ++k) wc.quat_snorm[k] = PackSnorm16(c.quat[size_t(k)]);
            wc.speed_cm = PackCm(c.speed);
            std::memcpy(pkt.data() + off, &wc, sizeof(wc));
            off += sizeof(wc);
        }

        for (unsigned i = 1; i < party::kCapacity; ++i) {
            if (room.members[i].presence == party::Presence::Empty) continue;
            SendToSlot(pkt.data(), pkt.size(), i, room.members[i].ipv4);
        }
    }
}

void DrainTrafficSnapshots(std::vector<TrafficSnapshot>& out) {
    out.clear();
    if (g_pending_traffic.empty()) return;
    out.swap(g_pending_traffic);
}

void ClearTrafficState() {
    g_pending_traffic.clear();
    g_traffic_asm = {};
    g_last_traffic_send = {};
}

void ClearRaceState() {
    g_remote_cars = {};
    g_pending_bots.clear();
    g_last_bot_send = {};
    g_last_car_send = {};
}

bool LatestRemoteCar(uint8_t game_slot, CarSample& out) {
    if (game_slot >= kMaxGameSlots) return false;
    const CarSample& s = g_remote_cars[game_slot];
    if (!s.valid || SteadyMs() - s.recv_ms > 2000) return false;
    out = s;
    return true;
}

const Snapshot& LatestRemote() { return g_remote; }

void Reset() {
    CloseSocket();
    g_remote = {};
    g_remote_cars = {};
    g_pending_bots.clear();
    g_pending_traffic.clear();
    g_traffic_asm = {};
    g_peer_endpoints = {};
    g_seq = 0;
    g_bot_seq = 0;
    g_traffic_seq = 0;
    g_car_seq = {};
    g_last_bot_send = {};
    g_last_traffic_send = {};
    g_last_car_send = {};
}

}  // namespace party_npcs
