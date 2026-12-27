#include "common/party.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

#include "core/log.h"

namespace party {
namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr auto kPoll = 25ms, kUpdate = 250ms;
constexpr auto kTimeout = 5s;
constexpr std::array<uint8_t, 4> kProtocol{'M', 'C', 'P', 1};
using Hello = std::array<uint8_t, kProtocol.size() + 1>;
using Listing = std::array<uint8_t, kProtocol.size() + 1 + kCapacity>;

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

template <class Incoming, class Outgoing>
struct Peer {
    Socket socket;
    Incoming input{};
    Outgoing output{};
    size_t received = 0, sent = Outgoing{}.size();
    Clock::time_point heard = Clock::now(), send_at{};

    bool Receive(bool& complete) {
        const int n =
            recv(socket.Get(), reinterpret_cast<char*>(input.data() + received), int(input.size() - received), 0);
        if (n == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) return true;
        if (n <= 0) return false;
        received += n;
        if (received == input.size()) {
            complete = true;
            received = 0;
            heard = Clock::now();
        }
        return true;
    }

    bool Send(const Outgoing& packet, Clock::time_point now) {
        if (sent == output.size()) {
            if (now < send_at) return true;
            output = packet;
            sent = 0;
            send_at = now + kUpdate;
        }
        const int n =
            send(socket.Get(), reinterpret_cast<const char*>(output.data() + sent), int(output.size() - sent), 0);
        if (n == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) return true;
        if (n <= 0) return false;
        sent += n;
        return true;
    }
};

std::mutex g_room_lock;
Room g_room;
std::atomic<Presence> g_here{Presence::Menu};
std::jthread g_worker;  // joins before the published state is destroyed

void Publish(const Room& room) {
    std::lock_guard lock(g_room_lock);
    if (room.state != g_room.state) LOGI("party: state %u", unsigned(room.state));
    for (unsigned i = 0; i < kCapacity; ++i) {
        if (room.players[i] != g_room.players[i])
            LOGI("party: player %u presence %u", i + 1, unsigned(room.players[i]));
    }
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

bool Valid(Presence p) { return p >= Presence::Menu && p <= Presence::Garage; }

template <class Packet>
bool HasVersion(const Packet& packet) {
    return std::equal(kProtocol.begin(), kProtocol.end(), packet.begin());
}

Hello Update() {
    Hello packet{};
    std::ranges::copy(kProtocol, packet.begin());
    packet.back() = uint8_t(g_here.load(std::memory_order_relaxed));
    return packet;
}

Listing List(const Room& room, unsigned slot) {
    Listing packet{};
    std::ranges::copy(kProtocol, packet.begin());
    packet[kProtocol.size()] = uint8_t(slot);
    std::transform(room.players.begin(), room.players.end(), packet.end() - kCapacity,
                   [](Presence p) { return uint8_t(p); });
    return packet;
}

bool ReadList(const Listing& data, Room& room) {
    const unsigned local = data[kProtocol.size()];
    if (!HasVersion(data) || !local || local >= kCapacity) return false;
    std::transform(data.end() - kCapacity, data.end(), room.players.begin(),
                   [](uint8_t byte) { return Presence(byte); });
    room.local = local;
    return Valid(room.players.front()) && Valid(room.players[local]) &&
           std::ranges::all_of(room.players, [](Presence p) { return p == Presence::Empty || Valid(p); });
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

    std::array<Peer<Hello, Listing>, kCapacity - 1> peers;
    Room room{State::Hosting};
    while (!stop.stop_requested()) {
        const auto now = Clock::now();
        if (Socket inbound{accept(listener.Get(), nullptr, nullptr)}) {
            auto slot = std::ranges::find_if(peers, [](const auto& peer) { return !peer.socket; });
            if (slot != peers.end()) *slot = {.socket = std::move(inbound)};
        }
        room.players[0] = g_here.load(std::memory_order_relaxed);
        for (unsigned i = 1; i < kCapacity; ++i) {
            auto& peer = peers[i - 1];
            if (!peer.socket) continue;
            bool complete = false;
            if (now - peer.heard > kTimeout || !peer.Receive(complete)) {
                peer = {};
                room.players[i] = Presence::Empty;
            } else if (complete) {
                const auto p = Presence(peer.input.back());
                if (HasVersion(peer.input) && Valid(p))
                    room.players[i] = p;
                else {
                    peer = {};
                    room.players[i] = Presence::Empty;
                }
            }
        }
        Publish(room);
        for (unsigned i = 1; i < kCapacity; ++i) {
            auto& peer = peers[i - 1];
            if (Valid(room.players[i]) && !peer.Send(List(room, i), now)) {
                peer = {};
                room.players[i] = Presence::Empty;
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
    Peer<Listing, Hello> peer{.socket = std::move(socket)};
    Room room{State::Joined};
    while (!stop.stop_requested()) {
        const auto now = Clock::now();
        bool complete = false;
        if (now - peer.heard > kTimeout || !peer.Send(Update(), now) || !peer.Receive(complete)) break;
        if (complete) {
            if (!ReadList(peer.input, room)) break;
            Publish(room);
        }
        std::this_thread::sleep_for(kPoll);
    }
    return room.local ? State::Disconnected : State::ConnectionFailed;
}

void Start(std::string_view address, bool hosting) {
    Leave();
    sockaddr_in addr{};
    if (!Address(address, hosting, addr)) return Publish({State::InvalidAddress});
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
    Publish({});
}

Room Snapshot() {
    std::lock_guard lock(g_room_lock);
    return g_room;
}

void Seen(Presence presence) { g_here.store(presence, std::memory_order_relaxed); }

}  // namespace party
