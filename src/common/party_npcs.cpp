#include "common/party_npcs.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <chrono>
#include <cstring>

#include "app/app.h"
#include "common/party.h"
#include "core/log.h"

namespace party_npcs {
namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr std::array<uint8_t, 4> kMagic{'M', 'C', 'N', 1};
constexpr auto kSendInterval = 66ms;  // ~15 Hz authoritative snapshots
constexpr auto kHeartbeatInterval = 1s;
constexpr auto kStaleAfter = 3s;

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
#pragma pack(pop)

SOCKET g_sock = INVALID_SOCKET;
bool g_wsa_ready = false;
uint16_t g_seq = 0;
Clock::time_point g_last_send{};
Clock::time_point g_last_heartbeat{};
Clock::time_point g_last_recv{};
Snapshot g_remote{};
std::array<sockaddr_in, party::kCapacity> g_peer_endpoints{};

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
    if (!party::Active() || !party::GetOptions().shared_npcs) {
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

const Snapshot& LatestRemote() { return g_remote; }

void Reset() {
    CloseSocket();
    g_remote = {};
    g_peer_endpoints = {};
    g_seq = 0;
}

}  // namespace party_npcs
