#include "common/party.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/log.h"

namespace party {
namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr auto kPoll = 10ms;
constexpr auto kUpdate = 150ms;
constexpr auto kPingInterval = 1s;
constexpr auto kTimeout = 15s;
constexpr auto kBarrierSafetyTimeout = 25s;
constexpr std::array<uint8_t, 4> kMagic{'M', 'C', 'P', 4};

enum class MsgType : uint8_t {
    ClientState = 1,
    RoomState = 2,
    Propose = 3,
    CastVote = 4,
    Cancel = 5,
    ActivityDone = 6,
    ReturnCity = 7,
    YieldAuthority = 8,
    ReturnLobby = 9,
    BarrierArm = 10,
    BarrierReady = 11,
    BarrierGo = 12,
    BarrierClear = 13,
    CareerCmd = 14,
    Ping = 15,
    Pong = 16,
    VehicleUpdate = 17,
};

#pragma pack(push, 1)
struct FrameHeader {
    std::array<uint8_t, 4> magic;
    uint8_t type;
    uint16_t size;
};

struct ClientStatePayload {
    uint8_t presence;
    uint8_t city;
    uint8_t rules;
    uint8_t flags;
    float pos[3];
    char name[24];
    CareerProgress career;
};

struct ProposePayload {
    uint8_t kind;
    uint8_t city;
    int16_t race_idx;
    uint32_t event_id;
    char event_name[48];
};

struct VotePayload {
    uint32_t proposal_id;
    uint32_t membership_rev;
    uint8_t accept;
};

struct ActivityDonePayload {
    uint32_t activity_id;
    uint8_t finished;
    uint8_t won;
    uint8_t rank;
    uint8_t is_career;
    uint16_t career_event_id;
};

struct BarrierEpochPayload {
    uint32_t epoch;
};

struct BarrierGoPayload {
    uint32_t epoch;
    uint32_t delay_ms;
    uint8_t ready_mask;
    uint8_t expected_mask;
};

struct CareerCmdPayload {
    uint8_t kind;
    uint8_t city;
    uint16_t event_id;
    int16_t race_idx;
    char event_name[48];
};

struct VehicleUpdatePayload {
    uint8_t game_slot;
    uint8_t use_arcade;
    int16_t sel_car;
    uint8_t data[kVehicleConfigSize];
};

struct PingPayload {
    uint32_t stamp_ms;
};

struct RoomStatePayload {
    uint8_t local_slot;
    uint8_t city_authority;
    uint8_t shared_cities_mask;
    uint8_t career_guide_slot;
    uint32_t membership_rev;
    uint32_t lobby_seq;
    Member members[kCapacity];
    CareerProgress career[kCapacity];
    VehicleSync vehicles[kCapacity];
    Proposal proposal;
    ActiveActivity activity;
    RaceSettings race_settings;
    BarrierState barrier;
    CareerCommand career_cmd;
};
#pragma pack(pop)

constexpr size_t kMaxPayload = sizeof(RoomStatePayload) + 512;

uint64_t SteadyMs() {
    using namespace std::chrono;
    return uint64_t(duration_cast<milliseconds>(Clock::now().time_since_epoch()).count());
}

struct Winsock {
    WSADATA data{};
    bool ready = WSAStartup(MAKEWORD(2, 2), &data) == 0;
    ~Winsock() {
        if (ready) WSACleanup();
    }
};

class Socket {
public:
    Socket() = default;
    explicit Socket(SOCKET socket) : handle_(socket) {
        u_long on = 1;
        if (*this && ioctlsocket(handle_, FIONBIO, &on) != 0) {
            Reset();
            return;
        }
        if (*this) {
            const BOOL nodelay = TRUE;
            setsockopt(handle_, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));
        }
    }
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    Socket(Socket&& other) noexcept : handle_(std::exchange(other.handle_, INVALID_SOCKET)) {}
    Socket& operator=(Socket&& other) noexcept {
        Reset();
        handle_ = std::exchange(other.handle_, INVALID_SOCKET);
        return *this;
    }
    ~Socket() { Reset(); }

    explicit operator bool() const { return handle_ != INVALID_SOCKET; }
    SOCKET Get() const { return handle_; }

private:
    void Reset() {
        if (*this) closesocket(std::exchange(handle_, INVALID_SOCKET));
    }
    SOCKET handle_ = INVALID_SOCKET;
};

struct QueuedMsg {
    MsgType type;
    std::vector<uint8_t> payload;
};

struct Connection {
    Socket socket;
    uint32_t peer_ipv4 = 0;
    uint16_t rtt_ms = 0;
    std::vector<uint8_t> rx;
    std::vector<uint8_t> tx;
    Clock::time_point heard = Clock::now();
    Clock::time_point next_state_at{};
    Clock::time_point next_ping_at{};

    void Enqueue(MsgType type, const void* data, size_t len) {
        FrameHeader hdr{kMagic, uint8_t(type), uint16_t(len)};
        const size_t start = tx.size();
        tx.resize(start + sizeof(hdr) + len);
        std::memcpy(tx.data() + start, &hdr, sizeof(hdr));
        if (len) std::memcpy(tx.data() + start + sizeof(hdr), data, len);
    }

    bool Flush() {
        while (!tx.empty()) {
            const int n = send(socket.Get(), reinterpret_cast<const char*>(tx.data()), int(tx.size()), 0);
            if (n == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) return true;
            if (n <= 0) return false;
            tx.erase(tx.begin(), tx.begin() + n);
        }
        return true;
    }

    bool ReadFrames(std::vector<QueuedMsg>& out) {
        uint8_t buf[4096];
        for (;;) {
            const int n = recv(socket.Get(), reinterpret_cast<char*>(buf), sizeof(buf), 0);
            if (n == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) break;
            if (n <= 0) return false;
            heard = Clock::now();
            rx.insert(rx.end(), buf, buf + n);
        }
        while (rx.size() >= sizeof(FrameHeader)) {
            FrameHeader hdr{};
            std::memcpy(&hdr, rx.data(), sizeof(hdr));
            if (hdr.magic != kMagic || hdr.size > kMaxPayload) return false;
            const size_t total = sizeof(FrameHeader) + hdr.size;
            if (rx.size() < total) break;
            QueuedMsg msg{MsgType(hdr.type), {}};
            if (hdr.size) msg.payload.assign(rx.begin() + sizeof(FrameHeader), rx.begin() + total);
            out.push_back(std::move(msg));
            rx.erase(rx.begin(), rx.begin() + total);
        }
        return true;
    }
};

std::mutex g_lock;
Room g_room;
Member g_local_member{.presence = Presence::Menu};
CareerProgress g_local_career{};
bool g_local_state_dirty = false;
Options g_options{};
RaceSettings g_host_race_settings{};
bool g_host_settings_dirty = false;
std::vector<QueuedMsg> g_outbound;
uint32_t g_host_ipv4 = 0;
uint32_t g_bind_ipv4 = 0;
std::array<char, 64> g_notice_title{};
std::array<char, 128> g_notice_detail{};
bool g_notice_positive = true;
Clock::time_point g_notice_until{};
WaitStatus g_wait_status{};
std::array<CareerEventSummary, kMaxSyncEvents> g_local_career_events{};
size_t g_local_career_event_count = 0;
std::jthread g_worker;

bool Valid(Presence p) { return p >= Presence::Menu && p <= Presence::Garage; }
bool InCity(Presence p) { return p == Presence::Driving || p == Presence::Paused; }

void CopyText(char* dst, size_t cap, std::string_view src) {
    const size_t n = std::min(cap - 1, src.size());
    std::memcpy(dst, src.data(), n);
    dst[n] = '\0';
}

ClientStatePayload LocalPayload() {
    std::lock_guard lock(g_lock);
    ClientStatePayload p{};
    p.presence = uint8_t(g_local_member.presence);
    p.city = g_local_member.city;
    p.rules = g_local_member.rules;
    p.flags = g_local_member.flags;
    std::memcpy(p.pos, g_local_member.pos.data(), sizeof(p.pos));
    std::memcpy(p.name, g_local_member.name.data(), sizeof(p.name));
    p.career = g_local_career;
    return p;
}

void Publish(const Room& room) {
    std::lock_guard lock(g_lock);
    if (room.state != g_room.state) LOGI("party: state %u", unsigned(room.state));
    for (unsigned i = 0; i < kCapacity; ++i) {
        if (room.players[i] != g_room.players[i])
            LOGI("party: player %u presence %u", i + 1, unsigned(room.players[i]));
    }
    if (room.city_authority != g_room.city_authority)
        LOGI("party: city authority -> slot %u", unsigned(room.city_authority));
    g_room = room;
}

bool Address(std::string_view text, bool hosting, sockaddr_in& out) {
    out.sin_family = AF_INET;
    out.sin_port = htons(kPort);
    if (hosting && text.empty()) return true;
    const std::string address(text);
    if (inet_pton(AF_INET, address.c_str(), &out.sin_addr) != 1) return false;
    return out.sin_addr.s_addr && (ntohl(out.sin_addr.s_addr) >> 24) < 224;
}

void ElectAuthority(Room& room, uint8_t avoid_slot = kNoSlot) {
    if (room.city_authority < kCapacity && room.city_authority != avoid_slot &&
        InCity(room.members[room.city_authority].presence)) {
        return;
    }
    for (unsigned i = 0; i < kCapacity; ++i) {
        if (i != avoid_slot && InCity(room.members[i].presence)) {
            room.city_authority = uint8_t(i);
            return;
        }
    }
    if (avoid_slot < kCapacity && InCity(room.members[avoid_slot].presence)) {
        room.city_authority = avoid_slot;
        return;
    }
    room.city_authority = kNoSlot;
}

// Compute adaptive Career campaign constraints across all active party members:
// - shared_cities_mask is the intersection of every player's unlocked cities (San Diego always allowed).
// - career_guide_slot is the active player with the lowest completed_count, so an advanced player helping
//   a beginner naturally plays through the beginner's active races, tournaments, and Hookmen.
void UpdateSharedCareerConstraints(Room& room) {
    uint8_t mask = 0x0F;
    bool any_career = false;
    uint8_t guide = 0;
    uint16_t min_completed = 0xFFFFu;
    for (unsigned i = 0; i < kCapacity; ++i) {
        if (room.members[i].presence == Presence::Empty) continue;
        const auto& cp = room.career[i];
        if (!cp.valid) continue;
        any_career = true;
        mask &= uint8_t(cp.unlocked_cities_mask | 1u);
        if (cp.completed_count < min_completed) {
            min_completed = cp.completed_count;
            guide = uint8_t(i);
        }
    }
    room.shared_cities_mask = any_career ? uint8_t(mask | 1u) : 1u;
    room.career_guide_slot = any_career ? guide : 0u;
}

uint8_t ActiveMemberMask(const Room& room) {
    uint8_t mask = 0;
    for (unsigned i = 0; i < kCapacity; ++i) {
        if (room.members[i].presence != Presence::Empty) mask |= uint8_t(1u << i);
    }
    return mask;
}

void CancelPendingProposal(Room& room, const char* reason) {
    if (!room.proposal.active || room.proposal.committed) return;
    LOGI("party: proposal %u cancelled (%s)", room.proposal.id, reason);
    room.proposal = {};
}

void CheckUnanimous(Room& room, uint32_t& next_activity_id, uint32_t& next_career_cmd_seq) {
    if (!room.proposal.active || room.proposal.committed) return;
    for (unsigned i = 0; i < kCapacity; ++i) {
        if (room.members[i].presence == Presence::Empty) continue;
        if (room.proposal.votes[i] == Vote::Declined) {
            CancelPendingProposal(room, "declined");
            return;
        }
        if (room.proposal.votes[i] != Vote::Accepted) return;
    }
    room.proposal.committed = true;
    room.activity.id = ++next_activity_id;
    room.activity.kind = room.proposal.kind;
    room.activity.city = room.proposal.city;
    room.activity.race_idx = room.proposal.race_idx;
    room.activity.event_id = room.proposal.event_id;
    room.activity.event_name = room.proposal.event_name;
    room.activity.return_to_city = false;
    room.activity.completed = false;
    room.activity.party_won = false;
    room.activity.winner_slot = kNoSlot;
    room.activity.reward_cash = 0;

    if (room.proposal.kind == ActivityKind::CareerRace && room.proposal.event_id != 0) {
        room.career_cmd.seq = ++next_career_cmd_seq;
        room.career_cmd.kind = CareerCmdKind::LaunchEvent;
        room.career_cmd.city = room.proposal.city;
        room.career_cmd.event_id = uint16_t(room.proposal.event_id);
        room.career_cmd.race_idx = room.proposal.race_idx;
        room.career_cmd.proposer = room.proposal.proposer;
        room.career_cmd.event_name = room.proposal.event_name;
    } else if (room.proposal.kind == ActivityKind::ChangeCity) {
        room.career_cmd.seq = ++next_career_cmd_seq;
        room.career_cmd.kind = CareerCmdKind::ChangeCity;
        room.career_cmd.city = room.proposal.city;
        room.career_cmd.event_id = 0;
        room.career_cmd.race_idx = -1;
        room.career_cmd.proposer = room.proposal.proposer;
        room.career_cmd.event_name = room.proposal.event_name;
    }

    LOGI("party: activity %u committed (%u, city %u, event %u)", room.activity.id, unsigned(room.activity.kind),
         unsigned(room.activity.city), room.activity.event_id);
}

void ReleaseBarrier(Room& room, std::array<Connection, kCapacity - 1>& peers, const char* reason) {
    if (!room.barrier.active || room.barrier.released) return;
    uint32_t max_half_rtt = 0;
    for (unsigned i = 1; i < kCapacity; ++i) {
        if (!peers[i - 1].socket || room.members[i].presence == Presence::Empty) continue;
        max_half_rtt = std::max<uint32_t>(max_half_rtt, uint32_t(peers[i - 1].rtt_ms / 2));
    }
    const uint32_t host_delay = std::clamp<uint32_t>(max_half_rtt + 45u, 45u, 300u);
    room.barrier.released = 1;
    room.barrier.go_delay_ms = host_delay;
    room.barrier.go_at_local_ms = SteadyMs() + host_delay;
    LOGI("party: barrier epoch %u GO (%s, ready=0x%X/0x%X, delay=%u ms)", room.barrier.epoch, reason,
         unsigned(room.barrier.ready_mask), unsigned(room.barrier.expected_mask), host_delay);

    for (unsigned i = 1; i < kCapacity; ++i) {
        auto& peer = peers[i - 1];
        if (!peer.socket || room.members[i].presence == Presence::Empty) continue;
        const uint32_t half_rtt = uint32_t(peer.rtt_ms / 2);
        const uint32_t peer_delay = host_delay > half_rtt ? (host_delay - half_rtt) : 0u;
        BarrierGoPayload go{room.barrier.epoch, peer_delay, room.barrier.ready_mask, room.barrier.expected_mask};
        peer.Enqueue(MsgType::BarrierGo, &go, sizeof(go));
        peer.Flush();
    }
}

bool HandleHostCommand(Room& room, unsigned slot, const QueuedMsg& msg, uint32_t& next_proposal_id,
                       uint32_t& next_activity_id, uint32_t& next_career_cmd_seq,
                       std::array<Connection, kCapacity - 1>& peers, Clock::time_point& barrier_armed_at) {
    switch (msg.type) {
        case MsgType::Propose: {
            if (msg.payload.size() != sizeof(ProposePayload)) return false;
            ProposePayload p{};
            std::memcpy(&p, msg.payload.data(), sizeof(p));
            room.proposal = {};
            room.proposal.id = ++next_proposal_id;
            room.proposal.membership_rev = room.membership_rev;
            room.proposal.proposer = uint8_t(slot);
            room.proposal.kind = ActivityKind(p.kind);
            room.proposal.city = p.city;
            room.proposal.race_idx = p.race_idx;
            room.proposal.event_id = p.event_id;
            std::memcpy(room.proposal.event_name.data(), p.event_name, sizeof(p.event_name));
            room.proposal.event_name.back() = '\0';
            room.proposal.votes.fill(Vote::Pending);
            room.proposal.votes[slot] = Vote::Accepted;
            room.proposal.active = true;
            LOGI("party: player %u proposed activity %u (kind %u, city %u, event %u)", slot + 1, room.proposal.id,
                 unsigned(p.kind), unsigned(p.city), p.event_id);
            CheckUnanimous(room, next_activity_id, next_career_cmd_seq);
            return true;
        }
        case MsgType::CastVote: {
            if (msg.payload.size() != sizeof(VotePayload)) return false;
            VotePayload v{};
            std::memcpy(&v, msg.payload.data(), sizeof(v));
            if (!room.proposal.active || room.proposal.committed) return false;
            if (v.proposal_id != room.proposal.id || v.membership_rev != room.membership_rev) return false;
            room.proposal.votes[slot] = v.accept ? Vote::Accepted : Vote::Declined;
            CheckUnanimous(room, next_activity_id, next_career_cmd_seq);
            return true;
        }
        case MsgType::Cancel:
            CancelPendingProposal(room, "cancelled");
            return true;
        case MsgType::ReturnCity:
            room.activity.return_to_city = true;
            room.proposal = {};
            return true;
        case MsgType::ReturnLobby:
            ++room.lobby_seq;
            room.proposal = {};
            room.barrier = {};
            LOGI("party: player %u requested Return to Lobby (seq=%u)", slot + 1, room.lobby_seq);
            return true;
        case MsgType::YieldAuthority:
            ElectAuthority(room, uint8_t(slot));
            return true;
        case MsgType::BarrierArm: {
            if (msg.payload.size() != sizeof(BarrierEpochPayload)) return false;
            BarrierEpochPayload b{};
            std::memcpy(&b, msg.payload.data(), sizeof(b));
            if (b.epoch == 0) return false;
            if (!room.barrier.active || b.epoch > room.barrier.epoch) {
                room.barrier = {};
                room.barrier.epoch = b.epoch;
                room.barrier.active = 1;
                room.barrier.released = 0;
                room.barrier.ready_mask = 0;
                room.barrier.expected_mask = ActiveMemberMask(room);
                barrier_armed_at = Clock::now();
                LOGI("party: barrier epoch %u armed (expected=0x%X)", b.epoch, unsigned(room.barrier.expected_mask));
                return true;
            }
            return false;
        }
        case MsgType::BarrierReady: {
            if (msg.payload.size() != sizeof(BarrierEpochPayload)) return false;
            BarrierEpochPayload b{};
            std::memcpy(&b, msg.payload.data(), sizeof(b));
            if (!room.barrier.active) {
                room.barrier = {};
                room.barrier.epoch = b.epoch ? b.epoch : 1u;
                room.barrier.active = 1;
                room.barrier.expected_mask = ActiveMemberMask(room);
                barrier_armed_at = Clock::now();
            }
            if (b.epoch != 0 && b.epoch != room.barrier.epoch && !room.barrier.released) {
                // Accept latest epoch if peer loaded slightly ahead of host's BarrierArm.
                if (b.epoch > room.barrier.epoch) {
                    room.barrier.epoch = b.epoch;
                    room.barrier.ready_mask = 0;
                    room.barrier.expected_mask = ActiveMemberMask(room);
                    barrier_armed_at = Clock::now();
                }
            }
            room.barrier.ready_mask |= uint8_t(1u << slot);
            room.barrier.expected_mask = ActiveMemberMask(room);
            LOGI("party: player %u barrier READY (epoch=%u, ready=0x%X/0x%X)", slot + 1, room.barrier.epoch,
                 unsigned(room.barrier.ready_mask), unsigned(room.barrier.expected_mask));
            if (!room.barrier.released &&
                (room.barrier.ready_mask & room.barrier.expected_mask) == room.barrier.expected_mask) {
                ReleaseBarrier(room, peers, "all players ready");
            }
            return true;
        }
        case MsgType::BarrierClear:
            if (room.barrier.active) {
                room.barrier = {};
                return true;
            }
            return false;
        case MsgType::CareerCmd: {
            if (msg.payload.size() != sizeof(CareerCmdPayload)) return false;
            CareerCmdPayload c{};
            std::memcpy(&c, msg.payload.data(), sizeof(c));
            room.career_cmd.seq = ++next_career_cmd_seq;
            room.career_cmd.kind = CareerCmdKind(c.kind);
            room.career_cmd.city = c.city;
            room.career_cmd.event_id = c.event_id;
            room.career_cmd.race_idx = c.race_idx;
            room.career_cmd.proposer = uint8_t(slot);
            std::memcpy(room.career_cmd.event_name.data(), c.event_name, sizeof(c.event_name));
            room.career_cmd.event_name.back() = '\0';
            if (room.career_cmd.kind == CareerCmdKind::LaunchEvent) {
                room.activity = {};
                room.activity.id = ++next_activity_id;
                room.activity.kind = ActivityKind::CareerRace;
                room.activity.city = c.city;
                room.activity.race_idx = c.race_idx;
                room.activity.event_id = c.event_id;
                room.activity.event_name = room.career_cmd.event_name;
            }
            LOGI("party: career cmd seq=%u kind=%u city=%u event=%u race_idx=%d from P%u", room.career_cmd.seq,
                 unsigned(c.kind), unsigned(c.city), unsigned(c.event_id), int(c.race_idx), slot + 1);
            return true;
        }
        case MsgType::VehicleUpdate: {
            if (msg.payload.size() != sizeof(VehicleUpdatePayload)) return false;
            VehicleUpdatePayload vu{};
            std::memcpy(&vu, msg.payload.data(), sizeof(vu));
            auto& vs = room.vehicles[slot];
            vs.seq += 1;
            vs.valid = 1;
            vs.game_slot = vu.game_slot;
            vs.use_arcade = vu.use_arcade;
            vs.sel_car = vu.sel_car;
            std::memcpy(vs.data.data(), vu.data, kVehicleConfigSize);
            LOGI("party: player %u updated vehicle (seq=%u, game_slot=%u, arcade=%u, sel=%d)", slot + 1, vs.seq,
                 unsigned(vs.game_slot), unsigned(vs.use_arcade), int(vs.sel_car));
            return true;
        }
        case MsgType::ActivityDone: {
            if (msg.payload.size() != sizeof(ActivityDonePayload)) return false;
            ActivityDonePayload d{};
            std::memcpy(&d, msg.payload.data(), sizeof(d));
            if (!d.finished) return false;
            // Strictly separate Arcade System Link races from Career Co-op races:
            // ONLY Career races (d.is_career != 0) can trigger shared Co-op Career victory rewards!
            if (!d.is_career) {
                LOGI("party: player %u finished Arcade race (won=%u) -> no Career reward", slot + 1, unsigned(d.won));
                return false;
            }
            if (room.activity.id == 0 || room.activity.kind != ActivityKind::CareerRace ||
                (d.activity_id != 0 && d.activity_id != room.activity.id)) {
                room.activity = {};
                room.activity.id = ++next_activity_id;
                room.activity.kind = ActivityKind::CareerRace;
                room.activity.city = room.members[slot].city < 4 ? room.members[slot].city : 0;
                room.activity.event_id = d.career_event_id;
                CopyText(room.activity.event_name.data(), room.activity.event_name.size(), "Career Co-op Race");
            } else if (d.career_event_id != 0 && room.activity.event_id == 0) {
                room.activity.event_id = d.career_event_id;
            }
            if (d.won && !room.activity.party_won) {
                room.activity.completed = true;
                room.activity.party_won = true;
                room.activity.winner_slot = uint8_t(slot);
                room.activity.reward_cash = 0;  // native CareerMgr applies real event cash & car unlocks
                LOGI("party: player %u won Career activity %u (event %u) -> TEAM VICTORY!", slot + 1, room.activity.id,
                     room.activity.event_id);
                return true;
            }
            return false;
        }
        default:
            return false;
    }
}

void ApplyClientState(Member& m, CareerProgress& cp, const ClientStatePayload& p) {
    m.presence = Presence(p.presence);
    m.city = p.city;
    m.rules = p.rules;
    m.flags = p.flags;
    std::memcpy(m.pos.data(), p.pos, sizeof(p.pos));
    std::memcpy(m.name.data(), p.name, sizeof(p.name));
    m.name.back() = '\0';
    cp = p.career;
    if (cp.active_count > kMaxSyncEvents) cp.active_count = uint16_t(kMaxSyncEvents);
    if (cp.detail_count > kMaxSyncEventDetails) cp.detail_count = uint16_t(kMaxSyncEventDetails);
    for (uint16_t i = 0; i < cp.detail_count; ++i) cp.event_details[i].name.back() = '\0';
}

State Serve(std::stop_token stop, const sockaddr_in& addr) {
    Socket listener(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    const BOOL exclusive = TRUE;
    if (!listener ||
        setsockopt(listener.Get(), SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive),
                   sizeof(exclusive)) != 0 ||
        bind(listener.Get(), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0 ||
        listen(listener.Get(), int(kCapacity - 1)) != 0)
        return State::ListenFailed;

    std::array<Connection, kCapacity - 1> peers;
    Room room{State::Hosting};
    room.membership_rev = 1;
    uint32_t next_proposal_id = 0;
    uint32_t next_activity_id = 0;
    uint32_t next_career_cmd_seq = 0;
    Clock::time_point barrier_armed_at{};
    std::vector<QueuedMsg> incoming;

    while (!stop.stop_requested()) {
        const auto now = Clock::now();
        bool dirty = false;

        sockaddr_in peer_addr{};
        int peer_len = sizeof(peer_addr);
        if (Socket inbound{accept(listener.Get(), reinterpret_cast<sockaddr*>(&peer_addr), &peer_len)}) {
            auto slot = std::ranges::find_if(peers, [](const auto& peer) { return !peer.socket; });
            if (slot != peers.end()) {
                *slot = {.socket = std::move(inbound), .peer_ipv4 = peer_addr.sin_addr.s_addr};
                room.membership_rev++;
                CancelPendingProposal(room, "member joined");
                dirty = true;
            }
        }

        // Apply local host state and any locally queued commands.
        const ClientStatePayload local_state = LocalPayload();
        const Presence prev_host_presence = room.members[0].presence;
        ApplyClientState(room.members[0], room.career[0], local_state);
        room.members[0].ipv4 = g_bind_ipv4;
        room.players[0] = room.members[0].presence;
        if (room.members[0].presence != prev_host_presence) dirty = true;

        {
            std::lock_guard lock(g_lock);
            incoming.swap(g_outbound);
            if (g_host_settings_dirty) {
                g_host_settings_dirty = false;
                dirty = true;
            }
            room.race_settings = g_host_race_settings;
        }
        for (const auto& cmd : incoming) {
            if (HandleHostCommand(room, 0, cmd, next_proposal_id, next_activity_id, next_career_cmd_seq, peers,
                                  barrier_armed_at)) {
                dirty = true;
            }
        }
        incoming.clear();

        // Process remote peers.
        for (unsigned i = 1; i < kCapacity; ++i) {
            auto& peer = peers[i - 1];
            if (!peer.socket) continue;
            incoming.clear();
            if (now - peer.heard > kTimeout || !peer.ReadFrames(incoming)) {
                peer = {};
                room.members[i] = {};
                room.career[i] = {};
                room.vehicles[i] = {};
                room.players[i] = Presence::Empty;
                room.membership_rev++;
                CancelPendingProposal(room, "member left");
                dirty = true;
                continue;
            }
            if (now >= peer.next_ping_at) {
                PingPayload ping{uint32_t(SteadyMs())};
                peer.Enqueue(MsgType::Ping, &ping, sizeof(ping));
                peer.next_ping_at = now + kPingInterval;
            }
            for (const auto& msg : incoming) {
                if (msg.type == MsgType::Pong && msg.payload.size() == sizeof(PingPayload)) {
                    PingPayload pong{};
                    std::memcpy(&pong, msg.payload.data(), sizeof(pong));
                    const uint32_t elapsed = uint32_t(SteadyMs()) - pong.stamp_ms;
                    if (elapsed < 2000u) {
                        peer.rtt_ms = peer.rtt_ms ? uint16_t((peer.rtt_ms * 3u + elapsed) / 4u) : uint16_t(elapsed);
                        room.members[i].rtt_ms = peer.rtt_ms;
                    }
                } else if (msg.type == MsgType::ClientState && msg.payload.size() == sizeof(ClientStatePayload)) {
                    ClientStatePayload cp{};
                    std::memcpy(&cp, msg.payload.data(), sizeof(cp));
                    if (!Valid(Presence(cp.presence))) {
                        peer = {};
                        room.members[i] = {};
                        room.career[i] = {};
                        room.players[i] = Presence::Empty;
                        room.membership_rev++;
                        CancelPendingProposal(room, "invalid presence");
                        dirty = true;
                        break;
                    }
                    const Presence prev_p = room.members[i].presence;
                    ApplyClientState(room.members[i], room.career[i], cp);
                    room.members[i].ipv4 = peer.peer_ipv4;
                    room.members[i].rtt_ms = peer.rtt_ms;
                    room.players[i] = room.members[i].presence;
                    if (prev_p != room.members[i].presence) dirty = true;
                } else {
                    if (HandleHostCommand(room, i, msg, next_proposal_id, next_activity_id, next_career_cmd_seq, peers,
                                          barrier_armed_at)) {
                        dirty = true;
                    }
                }
            }
            incoming.clear();
        }

        // Re-evaluate active start barrier (handles peer disconnect or safety timeout cleanly).
        if (room.barrier.active && !room.barrier.released) {
            room.barrier.expected_mask = ActiveMemberMask(room);
            if ((room.barrier.ready_mask & room.barrier.expected_mask) == room.barrier.expected_mask &&
                room.barrier.expected_mask != 0) {
                ReleaseBarrier(room, peers, "remaining players ready");
                dirty = true;
            } else if (now - barrier_armed_at >= kBarrierSafetyTimeout) {
                ReleaseBarrier(room, peers, "safety timeout");
                dirty = true;
            }
        }

        ElectAuthority(room);
        UpdateSharedCareerConstraints(room);
        Publish(room);

        // Broadcast authoritative room state immediately on any state change, or at kUpdate heartbeat.
        for (unsigned i = 1; i < kCapacity; ++i) {
            auto& peer = peers[i - 1];
            if (!peer.socket || !Valid(room.members[i].presence)) continue;
            if (dirty || now >= peer.next_state_at) {
                RoomStatePayload payload{};
                payload.local_slot = uint8_t(i);
                payload.city_authority = room.city_authority;
                payload.shared_cities_mask = room.shared_cities_mask;
                payload.career_guide_slot = room.career_guide_slot;
                payload.membership_rev = room.membership_rev;
                payload.lobby_seq = room.lobby_seq;
                std::memcpy(payload.members, room.members.data(), sizeof(payload.members));
                std::memcpy(payload.career, room.career.data(), sizeof(payload.career));
                std::memcpy(payload.vehicles, room.vehicles.data(), sizeof(payload.vehicles));
                payload.proposal = room.proposal;
                payload.activity = room.activity;
                payload.race_settings = room.race_settings;
                payload.barrier = room.barrier;
                payload.career_cmd = room.career_cmd;
                peer.Enqueue(MsgType::RoomState, &payload, sizeof(payload));
                peer.next_state_at = now + kUpdate;
            }
            if (!peer.Flush()) {
                peer = {};
                room.members[i] = {};
                room.career[i] = {};
                room.vehicles[i] = {};
                room.players[i] = Presence::Empty;
                room.membership_rev++;
                CancelPendingProposal(room, "send failed");
            }
        }
        std::this_thread::sleep_for(kPoll);
    }
    return State::Idle;
}

bool Connect(Socket& socket, const sockaddr_in& addr, std::stop_token stop) {
    if (connect(socket.Get(), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == 0) return true;
    if (WSAGetLastError() != WSAEWOULDBLOCK) return false;
    const auto until = Clock::now() + kTimeout;
    while (!stop.stop_requested() && Clock::now() < until) {
        fd_set writable{}, failed{};
        FD_SET(socket.Get(), &writable);
        FD_SET(socket.Get(), &failed);
        timeval wait{0, int(std::chrono::duration_cast<std::chrono::microseconds>(kPoll).count())};
        const int n = select(0, nullptr, &writable, &failed, &wait);
        if (n < 0 || FD_ISSET(socket.Get(), &failed)) return false;
        if (FD_ISSET(socket.Get(), &writable)) return true;
    }
    return false;
}

State FollowHost(std::stop_token stop, const sockaddr_in& addr) {
    Socket socket(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (!socket || !Connect(socket, addr, stop)) return State::ConnectionFailed;
    Connection peer{.socket = std::move(socket), .peer_ipv4 = addr.sin_addr.s_addr};
    Room room{State::Joined};
    std::vector<QueuedMsg> incoming, pending;

    while (!stop.stop_requested()) {
        const auto now = Clock::now();
        bool send_state = (now >= peer.next_state_at);
        {
            std::lock_guard lock(g_lock);
            pending.swap(g_outbound);
            if (g_local_state_dirty) {
                g_local_state_dirty = false;
                send_state = true;
            }
        }
        if (send_state) {
            const ClientStatePayload cp = LocalPayload();
            peer.Enqueue(MsgType::ClientState, &cp, sizeof(cp));
            peer.next_state_at = now + kUpdate;
        }
        for (const auto& cmd : pending) peer.Enqueue(cmd.type, cmd.payload.data(), cmd.payload.size());
        pending.clear();

        incoming.clear();
        if (now - peer.heard > kTimeout || !peer.Flush() || !peer.ReadFrames(incoming)) break;
        bool valid = true;
        for (const auto& msg : incoming) {
            if (msg.type == MsgType::Ping && msg.payload.size() == sizeof(PingPayload)) {
                peer.Enqueue(MsgType::Pong, msg.payload.data(), msg.payload.size());
                peer.Flush();
                continue;
            }
            if (msg.type == MsgType::BarrierGo && msg.payload.size() == sizeof(BarrierGoPayload)) {
                BarrierGoPayload go{};
                std::memcpy(&go, msg.payload.data(), sizeof(go));
                room.barrier.epoch = go.epoch;
                room.barrier.active = 1;
                room.barrier.released = 1;
                room.barrier.ready_mask = go.ready_mask;
                room.barrier.expected_mask = go.expected_mask;
                room.barrier.go_delay_ms = go.delay_ms;
                room.barrier.go_at_local_ms = SteadyMs() + go.delay_ms;
                LOGI("party: guest received BarrierGo epoch=%u delay=%u ms", go.epoch, go.delay_ms);
                Publish(room);
                continue;
            }
            if (msg.type != MsgType::RoomState || msg.payload.size() != sizeof(RoomStatePayload)) continue;
            RoomStatePayload rp{};
            std::memcpy(&rp, msg.payload.data(), sizeof(rp));
            if (!rp.local_slot || rp.local_slot >= kCapacity) {
                valid = false;
                break;
            }
            const uint32_t prev_go_epoch = room.barrier.released ? room.barrier.epoch : 0;
            const uint64_t prev_go_at = room.barrier.go_at_local_ms;

            room.local = rp.local_slot;
            room.city_authority = rp.city_authority;
            room.shared_cities_mask = rp.shared_cities_mask;
            room.career_guide_slot = rp.career_guide_slot;
            room.membership_rev = rp.membership_rev;
            room.lobby_seq = rp.lobby_seq;
            std::memcpy(room.members.data(), rp.members, sizeof(rp.members));
            std::memcpy(room.career.data(), rp.career, sizeof(rp.career));
            std::memcpy(room.vehicles.data(), rp.vehicles, sizeof(rp.vehicles));
            room.members[0].ipv4 = addr.sin_addr.s_addr;
            for (unsigned i = 0; i < kCapacity; ++i) room.players[i] = room.members[i].presence;
            room.proposal = rp.proposal;
            room.activity = rp.activity;
            room.race_settings = rp.race_settings;
            room.barrier = rp.barrier;
            room.career_cmd = rp.career_cmd;

            // Preserve guest-local monotonic go_at_local_ms (host's steady_clock epoch differs from guest's!)
            // and never let an older/cleared RoomState wipe a BarrierGo that the guest hasn't consumed yet.
            if (room.barrier.released) {
                if (prev_go_epoch == room.barrier.epoch && prev_go_at != 0) {
                    room.barrier.go_at_local_ms = prev_go_at;
                } else {
                    room.barrier.go_at_local_ms = SteadyMs();  // fallback if BarrierGo was superseded by RoomState
                }
            } else if (prev_go_epoch != 0 && room.barrier.epoch <= prev_go_epoch) {
                room.barrier.epoch = prev_go_epoch;
                room.barrier.active = 1;
                room.barrier.released = 1;
                room.barrier.go_at_local_ms = prev_go_at;
            } else {
                room.barrier.go_at_local_ms = 0;
            }

            Publish(room);
        }
        if (!valid) break;
        std::this_thread::sleep_for(kPoll);
    }
    return room.local ? State::Disconnected : State::ConnectionFailed;
}

void QueueCommand(MsgType type, const void* data, size_t len) {
    std::lock_guard lock(g_lock);
    QueuedMsg msg{type, {}};
    if (len) {
        const auto* bytes = static_cast<const uint8_t*>(data);
        msg.payload.assign(bytes, bytes + len);
    }
    g_outbound.push_back(std::move(msg));
}

void Start(std::string_view address, bool hosting) {
    Leave();
    sockaddr_in addr{};
    if (!Address(address, hosting, addr)) return Publish({State::InvalidAddress});
    {
        std::lock_guard lock(g_lock);
        g_outbound.clear();
        g_bind_ipv4 = hosting ? addr.sin_addr.s_addr : 0;
        g_host_ipv4 = addr.sin_addr.s_addr;
    }
    Publish({State::Starting});
    g_worker = std::jthread([addr, hosting](std::stop_token stop) {
        Winsock winsock;
        const State result = winsock.ready ? (hosting ? Serve(stop, addr) : FollowHost(stop, addr))
                                           : (hosting ? State::ListenFailed : State::ConnectionFailed);
        if (!stop.stop_requested()) Publish({result});
    });
}

}  // namespace

void Host(std::string_view address) { Start(address, true); }
void Join(std::string_view address) { Start(address, false); }

void Leave() {
    if (g_worker.joinable()) {
        g_worker.request_stop();
        g_worker.join();
    }
    {
        std::lock_guard lock(g_lock);
        g_outbound.clear();
        g_host_ipv4 = 0;
    }
    Publish({});
}

Room Snapshot() {
    std::lock_guard lock(g_lock);
    return g_room;
}

bool Active() {
    std::lock_guard lock(g_lock);
    return g_room.state == State::Hosting || g_room.state == State::Joined;
}

bool IsCityAuthority() {
    std::lock_guard lock(g_lock);
    if (g_room.state != State::Hosting && g_room.state != State::Joined) return false;
    return g_room.city_authority == g_room.local;
}

void Seen(Presence presence) {
    std::lock_guard lock(g_lock);
    if (g_local_member.presence != presence) {
        g_local_member.presence = presence;
        g_local_state_dirty = true;
    }
}

void UpdateLocal(Presence presence, uint8_t city, uint8_t rules, const std::array<float, 3>& pos,
                 std::string_view profile_name) {
    std::lock_guard lock(g_lock);
    if (g_local_member.presence != presence || g_local_member.city != city || g_local_member.rules != rules) {
        g_local_state_dirty = true;
    }
    g_local_member.presence = presence;
    g_local_member.city = city;
    g_local_member.rules = rules;
    g_local_member.pos = pos;
    if (!profile_name.empty()) CopyText(g_local_member.name.data(), g_local_member.name.size(), profile_name);
}

void UpdateLocalCareerProgress(const CareerProgress& progress) {
    std::lock_guard lock(g_lock);
    if (std::memcmp(&g_local_career, &progress, sizeof(progress)) != 0) {
        g_local_career = progress;
        g_local_state_dirty = true;
    }
}

void PublishLocalVehicle(uint8_t game_slot, uint8_t use_arcade, int16_t sel_car, const uint8_t* vehicle_data) {
    if (!vehicle_data) return;
    VehicleUpdatePayload vu{};
    vu.game_slot = game_slot;
    vu.use_arcade = use_arcade;
    vu.sel_car = sel_car;
    std::memcpy(vu.data, vehicle_data, kVehicleConfigSize);
    QueueCommand(MsgType::VehicleUpdate, &vu, sizeof(vu));
}

void SetLocalCareerEvents(const std::array<CareerEventSummary, kMaxSyncEvents>& events, size_t count) {
    std::lock_guard lock(g_lock);
    g_local_career_event_count = std::min(count, size_t(kMaxSyncEvents));
    for (size_t i = 0; i < g_local_career_event_count; ++i) g_local_career_events[i] = events[i];
}

size_t GetLocalCareerEvents(std::array<CareerEventSummary, kMaxSyncEvents>& out) {
    std::lock_guard lock(g_lock);
    for (size_t i = 0; i < g_local_career_event_count; ++i) out[i] = g_local_career_events[i];
    return g_local_career_event_count;
}

void NotifyEnteringGarage() { QueueCommand(MsgType::YieldAuthority, nullptr, 0); }

void NotifyExitingGarage() {}

void ProposeActivity(ActivityKind kind, uint8_t city, uint32_t event_id, std::string_view event_name,
                     int16_t race_idx) {
    ProposePayload p{};
    p.kind = uint8_t(kind);
    p.city = city;
    p.race_idx = race_idx;
    p.event_id = event_id;
    CopyText(p.event_name, sizeof(p.event_name), event_name);
    QueueCommand(MsgType::Propose, &p, sizeof(p));
}

void VoteProposal(uint32_t proposal_id, bool accept) {
    const Room room = Snapshot();
    VotePayload v{proposal_id, room.membership_rev, uint8_t(accept ? 1 : 0)};
    QueueCommand(MsgType::CastVote, &v, sizeof(v));
}

void CancelProposal() { QueueCommand(MsgType::Cancel, nullptr, 0); }

void ReportActivityResult(uint32_t activity_id, bool finished, bool won, uint8_t rank, bool is_career,
                          uint16_t career_event_id) {
    ActivityDonePayload d{activity_id, uint8_t(finished), uint8_t(won), rank, uint8_t(is_career), career_event_id};
    QueueCommand(MsgType::ActivityDone, &d, sizeof(d));
}

void ReturnToCity() { QueueCommand(MsgType::ReturnCity, nullptr, 0); }

void ReturnToLobby() { QueueCommand(MsgType::ReturnLobby, nullptr, 0); }

void SetRaceSettings(RaceSettings settings) {
    std::lock_guard lock(g_lock);
    if (settings.launch_seq == 0) settings.launch_seq = g_host_race_settings.launch_seq + 1;
    g_host_race_settings = settings;
    g_host_settings_dirty = true;
    if (g_room.state == State::Hosting || g_room.state == State::Idle) g_room.race_settings = settings;
}

RaceSettings GetRaceSettings() {
    std::lock_guard lock(g_lock);
    if (g_room.state == State::Joined) return g_room.race_settings;
    return g_host_race_settings;
}

void IssueCareerCommand(CareerCmdKind kind, uint8_t city, uint16_t event_id, std::string_view event_name,
                        int16_t race_idx) {
    CareerCmdPayload p{};
    p.kind = uint8_t(kind);
    p.city = city;
    p.event_id = event_id;
    p.race_idx = race_idx;
    CopyText(p.event_name, sizeof(p.event_name), event_name);
    QueueCommand(MsgType::CareerCmd, &p, sizeof(p));
}

void BeginRaceBarrier(uint32_t epoch) {
    BarrierEpochPayload b{epoch};
    QueueCommand(MsgType::BarrierArm, &b, sizeof(b));
}

void ReportBarrierReady(uint32_t epoch) {
    BarrierEpochPayload b{epoch};
    QueueCommand(MsgType::BarrierReady, &b, sizeof(b));
}

void ClearRaceBarrier() { QueueCommand(MsgType::BarrierClear, nullptr, 0); }

void PostNotice(std::string_view title, std::string_view detail, bool positive) {
    std::lock_guard lock(g_lock);
    CopyText(g_notice_title.data(), g_notice_title.size(), title);
    CopyText(g_notice_detail.data(), g_notice_detail.size(), detail);
    g_notice_positive = positive;
    g_notice_until = Clock::now() + 8s;
}

bool CurrentNotice(std::array<char, 64>& title, std::array<char, 128>& detail, bool& positive) {
    std::lock_guard lock(g_lock);
    if (Clock::now() >= g_notice_until || g_notice_title[0] == '\0') return false;
    title = g_notice_title;
    detail = g_notice_detail;
    positive = g_notice_positive;
    return true;
}

void SetWaitStatus(const WaitStatus& status) {
    std::lock_guard lock(g_lock);
    g_wait_status = status;
}

WaitStatus CurrentWaitStatus() {
    std::lock_guard lock(g_lock);
    return g_wait_status;
}

Options GetOptions() {
    std::lock_guard lock(g_lock);
    return g_options;
}

void SetOptions(const Options& options) {
    std::lock_guard lock(g_lock);
    g_options = options;
}

uint32_t HostIpv4() {
    std::lock_guard lock(g_lock);
    return g_host_ipv4;
}

uint32_t LocalBindIpv4() {
    std::lock_guard lock(g_lock);
    return g_bind_ipv4;
}

}  // namespace party
