// Places where the game takes the first player for the one at this computer. In a network game that is the host: a
// guest would open the map of somebody else's car, or crash on the controller that one does not have. The player here
// takes the first place while the game looks, and keeps its own.
#include <cstdint>

#include "game/city_parts.h"
#include "game/net_session.h"

using namespace net_session;

namespace {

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

}  // namespace

// The large map opens and closes: thiscall()
X86_EXTERN_FUNC(__imp__sub_00154550);
X86_FUNC(sub_00154550) {
    FirstPlayer here;
    __imp__sub_00154550(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_001545C0);
X86_FUNC(sub_001545C0) {
    FirstPlayer here;
    __imp__sub_001545C0(ctx, base);
}

// Its frame, which moves it by the player's controller: thiscall()
X86_EXTERN_FUNC(__imp__sub_000B2D80);
X86_FUNC(sub_000B2D80) {
    FirstPlayer here;
    __imp__sub_000B2D80(ctx, base);
}

// The music's frame: thiscall(). With the career's rules it asks the first player at 0x1D2C8, whom a city that is
// still loading after the garage does not have yet.
X86_EXTERN_FUNC(__imp__sub_0001D190);
X86_FUNC(sub_0001D190) {
    const uint32_t rules = R32(kGameRules);
    if (rules == 2 && !Player(0)) {
        W32(kGameRules, 1);
        __imp__sub_0001D190(ctx, base);
        W32(kGameRules, rules);
        return;
    }
    FirstPlayer here;
    __imp__sub_0001D190(ctx, base);
}

// A controller's frame: thiscall(), with none for the players of other computers
X86_EXTERN_FUNC(__imp__sub_002CAAD0);
X86_FUNC(sub_002CAAD0) {
    if (!ctx.ecx) return Return(ctx, 0, 0);
    __imp__sub_002CAAD0(ctx, base);
}

// The career's city, each frame: thiscall(). It looks at 0x1D9350 which race or rival the first player is near
X86_EXTERN_FUNC(__imp__sub_001D9330);
X86_FUNC(sub_001D9330) {
    FirstPlayer here;
    __imp__sub_001D9330(ctx, base);
}
