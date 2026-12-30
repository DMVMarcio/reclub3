#include "common/party_npcs.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <utility>

#include "app/app.h"
#include "common/party.h"
#include "core/log.h"

namespace party_npcs {

namespace {

using net_motion::Vec3;
using Magic = std::array<uint8_t, 4>;

constexpr Magic kHello{'M', 'C', 'N', 2};
constexpr Magic kPlayer{'M', 'C', 'V', 2};
constexpr Magic kBots{'M', 'C', 'B', 3};
constexpr Magic kTraffic{'M', 'C', 'T', 4};
constexpr Magic kKnocks{'M', 'C', 'K', 2};
constexpr unsigned kCarsPerPacket = 28;  // to stay under what a network passes on in one piece
constexpr uint64_t kPlayerEvery = 25, kBotsEvery = 25, kTrafficEvery = 33, kHelloEvery = 250;  // ms
constexpr uint64_t kQuiet = 2000;  // ms without news after which a player's car is the game's own again
constexpr size_t kWaiting = 32;    // snapshots not yet taken, as while a city loads

#pragma pack(push, 1)
struct WireHello {
    Magic magic;
    uint8_t party_slot;
};
struct WirePlayer {
    Magic magic;
    uint8_t game_slot;
    uint8_t party_slot;
    uint16_t seq;
    uint32_t sent_ms;
    net_motion::Pose pose;
    Vec3 vel;
};
struct WireHeader {
    Magic magic;
    uint32_t epoch;
    uint16_t seq;
    uint32_t sent_ms;
    uint8_t city;
    uint8_t count;
    uint8_t part;
    uint8_t parts;
    uint16_t set;
};
struct WireBot {
    uint8_t index;
    uint8_t flags;
    uint8_t life;
    Vec3 pos, vel, spin;
    net_motion::Quat turn;
    float speed;
};
struct WireTraffic {
    uint8_t slot;
    uint8_t model;
    uint8_t paint;
    uint8_t lamps;
    uint8_t flags;
    uint8_t life;
    uint16_t lane;
    Vec3 pos;
    std::array<int16_t, 3> vel_cm;
    std::array<int16_t, 4> turn;  // 32767 for 1
    int16_t speed_cm;
};
#pragma pack(pop)

SOCKET g_socket = INVALID_SOCKET;
std::array<sockaddr_in, party::kCapacity> g_ends{};  // where each member's packets come from
std::array<PlayerCar, kMaxPlayers> g_players{};
std::array<uint16_t, kMaxPlayers> g_player_seq{};
std::array<uint64_t, kMaxPlayers> g_player_sent{};
uint16_t g_bots_seq = 0, g_traffic_seq = 0;
uint64_t g_bots_sent = 0, g_traffic_sent = 0, g_hello_sent = 0;
std::vector<Bots> g_bots;
std::vector<Traffic> g_traffic;
std::vector<Knocks> g_knocks;
uint16_t g_knocks_seq = 0;
uint64_t g_knocks_sent = 0;
std::array<uint16_t, party::kCapacity> g_knocks_from{};  // the last of each member
Traffic g_partial;                                       // a snapshot whose packets have not all come
uint8_t g_partial_parts = 0;

uint64_t NowMs() { return uint64_t(net_motion::Now() * 1000); }

int16_t Packed(float value, float scale) {
    return std::isfinite(value) ? int16_t(std::clamp(std::lround(value * scale), -32767l, 32767l)) : int16_t(0);
}

bool Every(uint64_t& last, uint64_t ms) {
    const uint64_t now = NowMs();
    if (now - last < ms) return false;
    last = now;
    return true;
}

bool OpenSocket() {
    if (g_socket != INVALID_SOCKET) return true;
    static const bool ready = [] {
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    if (!ready) return false;
    SOCKET made = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (made == INVALID_SOCKET) return false;
    u_long on = 1;
    ioctlsocket(made, FIONBIO, &on);
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_port = htons(party::kNpcPort);
    if (const uint32_t chosen = party::LocalBindIpv4())
        at.sin_addr.s_addr = chosen;
    else if (const int copy = app::Instance())
        at.sin_addr.s_addr = htonl(0x7F000000u | uint32_t(copy));
    bool bound = bind(made, reinterpret_cast<const sockaddr*>(&at), sizeof(at)) == 0;
    // taken, as by another copy on this computer. Only the host is written to first, so any port does for the others
    if (!bound && party::Now().state == party::State::Joined) {
        at.sin_port = 0;
        bound = bind(made, reinterpret_cast<const sockaddr*>(&at), sizeof(at)) == 0;
    }
    if (!bound) {
        LOG_FIRST(1, "party: UDP port %u is taken, the others will not see smooth cars", unsigned(party::kNpcPort));
        closesocket(made);
        return false;
    }
    g_socket = made;
    return true;
}

void Send(const void* data, size_t size, const sockaddr_in& to) {
    if (to.sin_addr.s_addr)
        ::sendto(g_socket, static_cast<const char*>(data), int(size), 0, reinterpret_cast<const sockaddr*>(&to),
                 sizeof(to));
}

sockaddr_in End(uint32_t ipv4) {
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(party::kNpcPort);
    to.sin_addr.s_addr = ipv4;
    return to;
}

// from the host to everyone but one, from the others to the host, who passes it on
void Share(const party::Room& room, const void* data, size_t size, unsigned but = 0) {
    if (room.state == party::State::Joined) return Send(data, size, End(party::HostIpv4()));
    for (unsigned i = 1; i < party::kCapacity; i++) {
        if (i == but || room.members[i].presence == party::Presence::Empty) continue;
        Send(data, size, g_ends[i].sin_addr.s_addr ? g_ends[i] : End(room.members[i].ipv4));
    }
}

bool Loopback(uint32_t ipv4) { return (ntohl(ipv4) >> 24) == 127; }
bool SameHost(uint32_t a, uint32_t b) { return a == b || (Loopback(a) && Loopback(b)); }

// Whether it comes from the computer of that member. The host learns each one's port from its packets: a router may
// have changed it.
bool From(const party::Room& room, const sockaddr_in& source, unsigned slot) {
    const uint32_t ip = source.sin_addr.s_addr;
    if (room.state == party::State::Joined) return SameHost(ip, party::HostIpv4());
    if (!slot || slot >= party::kCapacity || room.members[slot].presence == party::Presence::Empty ||
        !SameHost(ip, room.members[slot].ipv4))
        return false;
    g_ends[slot] = source;
    return true;
}

bool SameEnd(const sockaddr_in& a, const sockaddr_in& b) {
    return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port;
}

template <class T>
void Store(std::vector<T>& waiting, T&& snapshot) {
    if (waiting.size() >= kWaiting) waiting.erase(waiting.begin());
    waiting.push_back(std::move(snapshot));
}

template <class Wire>
const Wire* Items(const uint8_t* data, size_t size, WireHeader& header, unsigned most) {
    std::memcpy(&header, data, sizeof(header));
    if (header.count > most || size != sizeof(header) + header.count * sizeof(Wire)) return nullptr;
    return reinterpret_cast<const Wire*>(data + sizeof(header));  // packed: any address does
}

Packet About(const WireHeader& h) {
    return {.epoch = h.epoch, .seq = h.seq, .sent_ms = h.sent_ms, .received_ms = NowMs(), .city = h.city};
}

void ReadPlayer(const party::Room& room, const uint8_t* data, const sockaddr_in& source) {
    WirePlayer w;
    std::memcpy(&w, data, sizeof(w));
    if (w.party_slot == room.local || w.game_slot >= kMaxPlayers || !From(room, source, w.party_slot)) return;
    if (!net_motion::Finite(w.vel) || !net_motion::Finite(w.pose.pos) || !net_motion::Finite(w.pose.right) ||
        !net_motion::Finite(w.pose.up) || !net_motion::Finite(w.pose.back))
        return;
    g_players[w.game_slot] = {.seq = w.seq, .sent_ms = w.sent_ms, .received_ms = NowMs(), .pose = w.pose, .vel = w.vel};
    if (room.state == party::State::Hosting) Share(room, data, sizeof(w), w.party_slot);
}

net_motion::Sample At(const WireBot& w, uint32_t sent_ms) {
    return {.sent = sent_ms * 0.001,
            .pos = w.pos,
            .vel = w.vel,
            .spin = w.spin,
            .turn = w.turn,
            .speed = w.speed,
            .flags = w.flags,
            .life = w.life};
}

WireBot Wire(uint8_t index, const net_motion::Sample& at) {
    return {index, at.flags, at.life, at.pos, at.vel, at.spin, at.turn, at.speed};
}

void ReadBots(const party::Room& room, const uint8_t* data, size_t size, const sockaddr_in& source) {
    WireHeader header;
    const WireBot* items = Items<WireBot>(data, size, header, kMaxBots);
    if (!items || room.state != party::State::Joined || !From(room, source, 0)) return;
    Bots out;
    static_cast<Packet&>(out) = About(header);
    out.set = header.set;
    for (unsigned i = 0; i < header.count; i++) {
        const WireBot& w = items[i];
        const Bot bot{.index = w.index, .at = At(w, header.sent_ms)};
        if (w.index < kMaxBots && Finite(bot.at)) out.bots.push_back(bot);
    }
    Store(g_bots, std::move(out));
}

// To whoever runs the traffic. `part` is the member that it comes from
void ReadKnocks(const party::Room& room, const uint8_t* data, size_t size, const sockaddr_in& source) {
    WireHeader header;
    const WireBot* items = Items<WireBot>(data, size, header, kMaxKnocked);
    const unsigned giver = room.city_authority, from = header.part;
    if (!items || giver >= party::kCapacity || from >= party::kCapacity || from == room.local) return;
    if (!From(room, source, from)) return;
    if (giver != room.local) {
        if (room.state == party::State::Hosting && giver != from) Send(data, size, g_ends[giver]);
        return;
    }
    if (int16_t(header.seq - g_knocks_from[from]) <= 0 && g_knocks_from[from]) return;
    g_knocks_from[from] = header.seq;
    Knocks out;
    static_cast<Packet&>(out) = About(header);
    out.from = uint8_t(from);
    for (unsigned i = 0; i < header.count; i++) {
        const Knocked car{.slot = items[i].index, .at = At(items[i], header.sent_ms)};
        if (car.slot < kMaxTrafficSlots && Finite(car.at)) out.cars.push_back(car);
    }
    Store(g_knocks, std::move(out));
}

void ReadTraffic(const party::Room& room, const uint8_t* data, size_t size, const sockaddr_in& source) {
    WireHeader header;
    const WireTraffic* items = Items<WireTraffic>(data, size, header, kCarsPerPacket);
    if (!items || !header.parts || header.parts > 4 || header.part >= header.parts) return;
    const unsigned giver = room.city_authority;
    if (giver == room.local || giver >= party::kCapacity) return;
    if (room.state == party::State::Joined) {
        if (!From(room, source, 0)) return;
    } else {
        if (!SameEnd(source, g_ends[giver])) return;
        Share(room, data, size, giver);
    }
    // all its packets, or none of them: a car that is missing has gone
    if (g_partial.epoch != header.epoch || g_partial.seq != header.seq || !g_partial_parts) {
        g_partial = {};
        static_cast<Packet&>(g_partial) = About(header);
        g_partial_parts = 0;
    }
    if (g_partial_parts & (1u << header.part)) return;
    g_partial_parts |= uint8_t(1u << header.part);
    for (unsigned i = 0; i < header.count; i++) {
        const WireTraffic& w = items[i];
        TrafficCar car{.slot = w.slot, .model = w.model, .paint = w.paint, .lamps = w.lamps, .lane = w.lane};
        car.at = {.sent = header.sent_ms * 0.001,
                  .pos = w.pos,
                  .speed = w.speed_cm * 0.01f,
                  .flags = w.flags,
                  .life = w.life};
        for (size_t k = 0; k < 3; k++) car.at.vel[k] = w.vel_cm[k] * 0.01f;
        for (size_t k = 0; k < 4; k++) car.at.turn[k] = w.turn[k] / 32767.0f;
        if (w.slot < kMaxTrafficSlots && Finite(car.at)) g_partial.cars.push_back(car);
    }
    if (g_partial_parts != (1u << header.parts) - 1) return;
    Store(g_traffic, std::exchange(g_partial, {}));
    g_partial_parts = 0;
}

void Reset() {
    if (g_socket != INVALID_SOCKET) closesocket(std::exchange(g_socket, INVALID_SOCKET));
    g_ends = {};
    ForgetRace();
    ForgetTraffic();
}

template <class Wire>
void SendItems(const party::Room& room, WireHeader header, const Wire* items) {
    uint8_t packet[sizeof(WireHeader) + 1200];
    static_assert(kCarsPerPacket * sizeof(WireTraffic) <= 1200 && kMaxBots * sizeof(WireBot) <= 1200 &&
                  kMaxKnocked * sizeof(WireBot) <= 1200);
    std::memcpy(packet, &header, sizeof(header));
    std::memcpy(packet + sizeof(header), items, header.count * sizeof(Wire));
    Share(room, packet, sizeof(header) + header.count * sizeof(Wire));
}

}  // namespace

void Pump() {
    if (!party::Active()) return Reset();
    if (!OpenSocket()) return;
    const party::Room room = party::Snapshot();
    // so that the host knows where to write to before this computer has a car to tell about
    if (room.state == party::State::Joined && room.local && Every(g_hello_sent, kHelloEvery)) {
        const WireHello hello{kHello, uint8_t(room.local)};
        Share(room, &hello, sizeof(hello));
    }
    uint8_t data[2048];
    for (;;) {
        sockaddr_in source{};
        int length = sizeof(source);
        const int got = ::recvfrom(g_socket, reinterpret_cast<char*>(data), sizeof(data), 0,
                                   reinterpret_cast<sockaddr*>(&source), &length);
        // Windows tells here that an earlier packet found nobody
        if (got == SOCKET_ERROR && WSAGetLastError() == WSAECONNRESET) continue;
        if (got <= 0) break;
        const size_t size = size_t(got);
        const auto is = [&](const Magic& magic) { return !std::memcmp(data, magic.data(), magic.size()); };
        if (size == sizeof(WireHello) && is(kHello)) {
            if (room.state == party::State::Hosting) From(room, source, data[sizeof(Magic)]);
        } else if (size == sizeof(WirePlayer) && is(kPlayer)) {
            ReadPlayer(room, data, source);
        } else if (size >= sizeof(WireHeader) && is(kBots)) {
            ReadBots(room, data, size, source);
        } else if (size >= sizeof(WireHeader) && is(kTraffic)) {
            ReadTraffic(room, data, size, source);
        } else if (size >= sizeof(WireHeader) && is(kKnocks)) {
            ReadKnocks(room, data, size, source);
        }
    }
}

void SendPlayer(uint8_t game_slot, const net_motion::Pose& pose, const Vec3& vel) {
    if (game_slot >= kMaxPlayers || g_socket == INVALID_SOCKET || !Every(g_player_sent[game_slot], kPlayerEvery))
        return;
    const party::Room room = party::Snapshot();
    const WirePlayer w{kPlayer, game_slot, uint8_t(room.local), ++g_player_seq[game_slot], uint32_t(NowMs()),
                       pose,    vel};
    Share(room, &w, sizeof(w));
}

void SendBots(uint32_t epoch, uint8_t city, uint16_t set, const std::vector<Bot>& bots) {
    if (bots.empty() || g_socket == INVALID_SOCKET || !Every(g_bots_sent, kBotsEvery)) return;
    std::array<WireBot, kMaxBots> items;
    const size_t count = std::min(bots.size(), items.size());
    for (size_t i = 0; i < count; i++) items[i] = Wire(bots[i].index, bots[i].at);
    SendItems(party::Snapshot(), {kBots, epoch, ++g_bots_seq, uint32_t(NowMs()), city, uint8_t(count), 0, 1, set},
              items.data());
}

void SendKnocks(uint32_t epoch, uint8_t city, const std::vector<Knocked>& cars) {
    if (cars.empty() || g_socket == INVALID_SOCKET || !Every(g_knocks_sent, kTrafficEvery)) return;
    std::array<WireBot, kMaxKnocked> items;
    const size_t count = std::min(cars.size(), items.size());
    for (size_t i = 0; i < count; i++) items[i] = Wire(cars[i].slot, cars[i].at);
    if (!++g_knocks_seq) ++g_knocks_seq;  // 0 is for nothing yet
    const party::Room room = party::Snapshot();
    SendItems(room, {kKnocks, epoch, g_knocks_seq, uint32_t(NowMs()), city, uint8_t(count), uint8_t(room.local), 1, 0},
              items.data());
}

void SendTraffic(uint32_t epoch, uint8_t city, const std::vector<TrafficCar>& cars) {
    if (g_socket == INVALID_SOCKET || !Every(g_traffic_sent, kTrafficEvery)) return;
    const party::Room room = party::Snapshot();
    const size_t count = std::min<size_t>(cars.size(), kMaxTraffic);
    std::array<WireTraffic, kMaxTraffic> items;
    for (size_t i = 0; i < count; i++) {
        const TrafficCar& c = cars[i];
        WireTraffic& w = items[i];
        w = {c.slot, c.model, c.paint, c.lamps, c.at.flags, c.at.life, c.lane, c.at.pos, {}, {}, 0};
        for (size_t k = 0; k < 3; k++) w.vel_cm[k] = Packed(c.at.vel[k], 100);
        for (size_t k = 0; k < 4; k++) w.turn[k] = Packed(c.at.turn[k], 32767);
        w.speed_cm = Packed(c.at.speed, 100);
    }
    const uint8_t parts = uint8_t(std::max<size_t>((count + kCarsPerPacket - 1) / kCarsPerPacket, 1));
    WireHeader header{kTraffic, epoch, ++g_traffic_seq, uint32_t(NowMs()), city, 0, 0, parts, 0};
    for (; header.part < parts; header.part++) {
        const size_t first = size_t(header.part) * kCarsPerPacket;
        header.count = uint8_t(std::min<size_t>(count - first, kCarsPerPacket));
        SendItems(room, header, items.data() + first);
    }
}

bool LatestPlayer(uint8_t game_slot, PlayerCar& out) {
    if (game_slot >= kMaxPlayers || !g_players[game_slot].received_ms) return false;
    out = g_players[game_slot];
    return NowMs() - out.received_ms < kQuiet;
}

std::vector<Bots> TakeBots() { return std::exchange(g_bots, {}); }
std::vector<Traffic> TakeTraffic() { return std::exchange(g_traffic, {}); }
std::vector<Knocks> TakeKnocks() { return std::exchange(g_knocks, {}); }

void ForgetRace() {
    g_players = {};
    g_bots.clear();
}

void ForgetTraffic() {
    g_traffic.clear();
    g_knocks.clear();
    g_knocks_from = {};
    g_partial = {};
    g_partial_parts = 0;
}

}  // namespace party_npcs
