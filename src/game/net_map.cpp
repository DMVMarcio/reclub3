// The other players on the race's small map and on the city's, told apart from the rivals.
#include <algorithm>
#include <array>

#include "common/party.h"
#include "game/net_session.h"

using namespace net_session;

namespace {

constexpr uint32_t kMapLooks = 0x507508;  // [this]: the colours and sizes of what the maps show, 4 floats a colour
constexpr uint32_t kRivalColour = 0x40;   // in it: the game draws the players of a network game in it too
constexpr std::array kPurple = {0.78f, 0.27f, 1.0f, 1.0f};

bool IsPlayer(uint32_t racer) {
    const uint32_t players = R32(kPlayers), count = std::min(R32(players + 0x28), 8u);
    for (uint32_t i = 0; i < count; i++)
        if (R32(players + 8 + i * 4) == racer) return true;
    return false;
}

}  // namespace

// The mark of a car on a map: thiscall(racer, colour, ...)
X86_EXTERN_FUNC(__imp__sub_000BE140);
X86_FUNC(sub_000BE140) {
    const uint32_t colour = R32(ctx.esp + 8);
    if (!party::g_player_colour || !Online() || colour != R32(kMapLooks) + kRivalColour || !IsPlayer(R32(ctx.esp + 4)))
        return __imp__sub_000BE140(ctx, base);
    auto& shown = G<std::array<float, 4>>(colour);
    const auto rivals = shown;
    shown = kPurple;
    shown[3] = rivals[3];
    __imp__sub_000BE140(ctx, base);
    shown = rivals;
}
