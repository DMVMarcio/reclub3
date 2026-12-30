#pragma once
#include <cstdint>

#include "game/city_parts.h"
#include "game/net_session.h"

// Lends the first place to the player at this computer for as long as it lives. The career's code asks for player 0,
// whom a guest knows only as a car of the network, without a display or a controller.
namespace net_session {

class FirstPlayer {
public:
    FirstPlayer() {
        const uint32_t slot = LocalSlot();
        if (!slot) return;
        const uint32_t players = R32(kPlayers), config = R32(kGameConfig);
        if (players) Lend(players + 8, players + 8 + slot * 4, player_);
        Lend(config + kCars, config + kCars + slot * kCarStride, car_);
    }
    ~FirstPlayer() {
        for (const Lent& lent : {player_, car_})
            if (lent.at) W32(lent.at, lent.was);
    }
    FirstPlayer(const FirstPlayer&) = delete;
    FirstPlayer& operator=(const FirstPlayer&) = delete;

private:
    struct Lent {
        uint32_t at = 0, was = 0;
    } player_, car_;
    static void Lend(uint32_t first, uint32_t own, Lent& lent) {
        if (!city_parts::Filled(R32(own))) return;
        lent = {first, R32(first)};
        W32(first, R32(own));
    }
};

}  // namespace net_session
