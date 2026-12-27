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

constexpr auto kPoll = 25ms, kUpdate = 200ms;
constexpr auto kTimeout = 5s;
constexpr std::array<uint8_t, 4> kMagic{'M', 'C', 'P', 2};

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
};

struct ProposePayload {
    uint8_t kind;
    uint8_t city;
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
};

struct RoomStatePayload {
    uint8_t local_slot;
    uint8_t city_authority;
    uint32_t membership_rev;
    uint32_t lobby_seq;
    Member members[kCapacity];
    Proposal proposal;
    ActiveActivity activity;
    RaceSettings race_settings;
};
#pragma pack(pop)

constexpr size_t kMaxPayload = sizeof(RoomStatePayload) + 64;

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
        if (*this && ioctlsocket(handle_, FIONBIO, &on) != 0) Reset();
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
    std::vector<uint8_t> rx;
    std::vector<uint8_t> tx;
    Clock::time_point heard = Clock::now();
    Clock::time_point next_state_at{};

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
        uint8_t buf[2048];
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
Options g_options{};
RaceSettings g_host_race_settings{};
std::vector<QueuedMsg> g_outbound;
uint32_t g_host_ipv4 = 0;
uint32_t g_bind_ipv4 = 0;
std::array<char, 64> g_notice_title{};
std::array<char, 128> g_notice_detail{};
bool g_notice_positive = true;
Clock::time_point g_notice_until{};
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

void CancelPendingProposal(Room& room, const char* reason) {
    if (!room.proposal.active || room.proposal.committed) return;
    LOGI("party: proposal %u cancelled (%s)", room.proposal.id, reason);
    room.proposal = {};
}

void CheckUnanimous(Room& room, uint32_t& next_activity_id) {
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
    room.activity.event_id = room.proposal.event_id;
    room.activity.event_name = room.proposal.event_name;
    room.activity.return_to_city = false;
    room.activity.completed = false;
    room.activity.party_won = false;
    room.activity.winner_slot = kNoSlot;
    room.activity.reward_cash = 0;
    LOGI("party: activity %u committed (%u, city %u, event %u)", room.activity.id, unsigned(room.activity.kind),
         unsigned(room.activity.city), room.activity.event_id);
}

uint32_t CityRewardCash(uint8_t city) {
    constexpr uint32_t kPayouts[] = {2500, 4500, 7500, 12000};
    return city < 4 ? kPayouts[city] : kPayouts[0];
}

void HandleHostCommand(Room& room, unsigned slot, const QueuedMsg& msg, uint32_t& next_proposal_id,
                       uint32_t& next_activity_id) {
    switch (msg.type) {
        case MsgType::Propose: {
            if (msg.payload.size() != sizeof(ProposePayload)) return;
            ProposePayload p{};
            std::memcpy(&p, msg.payload.data(), sizeof(p));
            room.proposal = {};
            room.proposal.id = ++next_proposal_id;
            room.proposal.membership_rev = room.membership_rev;
            room.proposal.proposer = uint8_t(slot);
            room.proposal.kind = ActivityKind(p.kind);
            room.proposal.city = p.city;
            room.proposal.event_id = p.event_id;
            std::memcpy(room.proposal.event_name.data(), p.event_name, sizeof(p.event_name));
            room.proposal.event_name.back() = '\0';
            room.proposal.votes.fill(Vote::Pending);
            room.proposal.votes[slot] = Vote::Accepted;
            room.proposal.active = true;
            LOGI("party: player %u proposed activity %u (kind %u, city %u, event %u)", slot + 1, room.proposal.id,
                 unsigned(p.kind), unsigned(p.city), p.event_id);
            CheckUnanimous(room, next_activity_id);
            break;
        }
        case MsgType::CastVote: {
            if (msg.payload.size() != sizeof(VotePayload)) return;
            VotePayload v{};
            std::memcpy(&v, msg.payload.data(), sizeof(v));
            if (!room.proposal.active || room.proposal.committed) return;
            if (v.proposal_id != room.proposal.id || v.membership_rev != room.membership_rev) return;
            room.proposal.votes[slot] = v.accept ? Vote::Accepted : Vote::Declined;
            CheckUnanimous(room, next_activity_id);
            break;
        }
        case MsgType::Cancel:
            CancelPendingProposal(room, "cancelled");
            break;
        case MsgType::ReturnCity:
            room.activity.return_to_city = true;
            room.proposal = {};
            break;
        case MsgType::ReturnLobby:
            ++room.lobby_seq;
            room.proposal = {};
            LOGI("party: player %u requested Return to Lobby (seq=%u)", slot + 1, room.lobby_seq);
            break;
        case MsgType::YieldAuthority:
            ElectAuthority(room, uint8_t(slot));
            break;
        case MsgType::ActivityDone: {
            if (msg.payload.size() != sizeof(ActivityDonePayload)) return;
            ActivityDonePayload d{};
            std::memcpy(&d, msg.payload.data(), sizeof(d));
            if (!d.finished) return;
            // Allow co-op victory sharing both for proposed party activities and direct System Link races.
            if (room.activity.id == 0 || (d.activity_id != 0 && d.activity_id != room.activity.id)) {
                room.activity = {};
                room.activity.id = ++next_activity_id;
                room.activity.kind = ActivityKind::CareerRace;
                room.activity.city = room.members[slot].city < 4 ? room.members[slot].city : 0;
                CopyText(room.activity.event_name.data(), room.activity.event_name.size(), "Co-op Race");
            }
            if (d.won && !room.activity.party_won) {
                room.activity.completed = true;
                room.activity.party_won = true;
                room.activity.winner_slot = uint8_t(slot);
                room.activity.reward_cash = CityRewardCash(room.activity.city);
                LOGI("party: player %u won activity %u -> shared co-op victory ($%u)", slot + 1, room.activity.id,
                     room.activity.reward_cash);
            }
            break;
        }
        default:
            break;
    }
}

void ApplyClientState(Member& m, const ClientStatePayload& p) {
    m.presence = Presence(p.presence);
    m.city = p.city;
    m.rules = p.rules;
    m.flags = p.flags;
    std::memcpy(m.pos.data(), p.pos, sizeof(p.pos));
    std::memcpy(m.name.data(), p.name, sizeof(p.name));
    m.name.back() = '\0';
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
    std::vector<QueuedMsg> incoming;

    while (!stop.stop_requested()) {
        const auto now = Clock::now();
        sockaddr_in peer_addr{};
        int peer_len = sizeof(peer_addr);
        if (Socket inbound{accept(listener.Get(), reinterpret_cast<sockaddr*>(&peer_addr), &peer_len)}) {
            auto slot = std::ranges::find_if(peers, [](const auto& peer) { return !peer.socket; });
            if (slot != peers.end()) {
                *slot = {.socket = std::move(inbound), .peer_ipv4 = peer_addr.sin_addr.s_addr};
                room.membership_rev++;
                CancelPendingProposal(room, "member joined");
            }
        }

        // Apply local host state and any locally queued commands.
        const ClientStatePayload local_state = LocalPayload();
        ApplyClientState(room.members[0], local_state);
        room.members[0].ipv4 = g_bind_ipv4;
        room.players[0] = room.members[0].presence;
        {
            std::lock_guard lock(g_lock);
            incoming.swap(g_outbound);
        }
        for (const auto& cmd : incoming) HandleHostCommand(room, 0, cmd, next_proposal_id, next_activity_id);
        incoming.clear();

        // Process remote peers.
        for (unsigned i = 1; i < kCapacity; ++i) {
            auto& peer = peers[i - 1];
            if (!peer.socket) continue;
            incoming.clear();
            if (now - peer.heard > kTimeout || !peer.ReadFrames(incoming)) {
                peer = {};
                room.members[i] = {};
                room.players[i] = Presence::Empty;
                room.membership_rev++;
                CancelPendingProposal(room, "member left");
                continue;
            }
            for (const auto& msg : incoming) {
                if (msg.type == MsgType::ClientState && msg.payload.size() == sizeof(ClientStatePayload)) {
                    ClientStatePayload cp{};
                    std::memcpy(&cp, msg.payload.data(), sizeof(cp));
                    if (!Valid(Presence(cp.presence))) {
                        peer = {};
                        room.members[i] = {};
                        room.players[i] = Presence::Empty;
                        room.membership_rev++;
                        CancelPendingProposal(room, "invalid presence");
                        break;
                    }
                    ApplyClientState(room.members[i], cp);
                    room.members[i].ipv4 = peer.peer_ipv4;
                    room.players[i] = room.members[i].presence;
                } else {
                    HandleHostCommand(room, i, msg, next_proposal_id, next_activity_id);
                }
            }
        }

        ElectAuthority(room);
        {
            std::lock_guard lock(g_lock);
            room.race_settings = g_host_race_settings;
        }
        Publish(room);

        // Broadcast authoritative room state to connected peers.
        for (unsigned i = 1; i < kCapacity; ++i) {
            auto& peer = peers[i - 1];
            if (!peer.socket || !Valid(room.members[i].presence)) continue;
            if (now >= peer.next_state_at) {
                RoomStatePayload payload{};
                payload.local_slot = uint8_t(i);
                payload.city_authority = room.city_authority;
                payload.membership_rev = room.membership_rev;
                payload.lobby_seq = room.lobby_seq;
                std::memcpy(payload.members, room.members.data(), sizeof(payload.members));
                payload.proposal = room.proposal;
                payload.activity = room.activity;
                payload.race_settings = room.race_settings;
                peer.Enqueue(MsgType::RoomState, &payload, sizeof(payload));
                peer.next_state_at = now + kUpdate;
            }
            if (!peer.Flush()) {
                peer = {};
                room.members[i] = {};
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
        if (now >= peer.next_state_at) {
            const ClientStatePayload cp = LocalPayload();
            peer.Enqueue(MsgType::ClientState, &cp, sizeof(cp));
            peer.next_state_at = now + kUpdate;
        }
        {
            std::lock_guard lock(g_lock);
            pending.swap(g_outbound);
        }
        for (const auto& cmd : pending) peer.Enqueue(cmd.type, cmd.payload.data(), cmd.payload.size());
        pending.clear();

        incoming.clear();
        if (now - peer.heard > kTimeout || !peer.Flush() || !peer.ReadFrames(incoming)) break;
        bool valid = true;
        for (const auto& msg : incoming) {
            if (msg.type != MsgType::RoomState || msg.payload.size() != sizeof(RoomStatePayload)) continue;
            RoomStatePayload rp{};
            std::memcpy(&rp, msg.payload.data(), sizeof(rp));
            if (!rp.local_slot || rp.local_slot >= kCapacity) {
                valid = false;
                break;
            }
            room.local = rp.local_slot;
            room.city_authority = rp.city_authority;
            room.membership_rev = rp.membership_rev;
            room.lobby_seq = rp.lobby_seq;
            std::memcpy(room.members.data(), rp.members, sizeof(rp.members));
            room.members[0].ipv4 = addr.sin_addr.s_addr;
            for (unsigned i = 0; i < kCapacity; ++i) room.players[i] = room.members[i].presence;
            room.proposal = rp.proposal;
            room.activity = rp.activity;
            room.race_settings = rp.race_settings;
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
        g_host_ipv4 = hosting ? addr.sin_addr.s_addr : addr.sin_addr.s_addr;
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
    g_local_member.presence = presence;
}

void UpdateLocal(Presence presence, uint8_t city, uint8_t rules, const std::array<float, 3>& pos,
                 std::string_view profile_name) {
    std::lock_guard lock(g_lock);
    g_local_member.presence = presence;
    g_local_member.city = city;
    g_local_member.rules = rules;
    g_local_member.pos = pos;
    if (!profile_name.empty()) CopyText(g_local_member.name.data(), g_local_member.name.size(), profile_name);
}

void NotifyEnteringGarage() { QueueCommand(MsgType::YieldAuthority, nullptr, 0); }

void NotifyExitingGarage() {}

void ProposeActivity(ActivityKind kind, uint8_t city, uint32_t event_id, std::string_view event_name) {
    ProposePayload p{};
    p.kind = uint8_t(kind);
    p.city = city;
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

void ReportActivityResult(uint32_t activity_id, bool finished, bool won, uint8_t rank) {
    ActivityDonePayload d{activity_id, uint8_t(finished), uint8_t(won), rank};
    QueueCommand(MsgType::ActivityDone, &d, sizeof(d));
}

void ReturnToCity() { QueueCommand(MsgType::ReturnCity, nullptr, 0); }

void ReturnToLobby() { QueueCommand(MsgType::ReturnLobby, nullptr, 0); }

void SetRaceSettings(RaceSettings settings) {
    std::lock_guard lock(g_lock);
    g_host_race_settings = settings;
    if (g_room.state == State::Hosting || g_room.state == State::Idle) g_room.race_settings = settings;
}

RaceSettings GetRaceSettings() {
    std::lock_guard lock(g_lock);
    if (g_room.state == State::Joined) return g_room.race_settings;
    return g_host_race_settings;
}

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

WaitStatus g_wait_status{};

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
