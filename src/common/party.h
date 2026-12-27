#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace party {

constexpr unsigned kCapacity = 4;
constexpr uint16_t kPort = 31030;

enum class Presence : uint8_t { Empty, Menu, Loading, Driving, Paused, Garage };
enum class State : uint8_t {
    Idle,
    Starting,
    Hosting,
    Joined,
    InvalidAddress,
    ListenFailed,
    ConnectionFailed,
    Disconnected
};

struct Room {
    State state = State::Idle;
    std::array<Presence, kCapacity> players{};
    unsigned local = 0;
};

// The control connection lives independently of the guest image and its race lobby.
void Host(std::string_view local_ipv4);
void Join(std::string_view host_ipv4);
void Leave();
Room Snapshot();
void Seen(Presence presence);

}  // namespace party
