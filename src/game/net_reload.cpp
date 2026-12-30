#include "game/net_reload.h"

#include "core/log.h"
#include "game/city_parts.h"
#include "game/menus.h"
#include "game/net_session.h"

using namespace net_session;
using menus::ThisCall;

namespace {

constexpr uint32_t kCopyConfig = 0x26B2E0;                            // thiscall(from) on a game config
constexpr uint32_t kPlayerCar = 0x14, kCarSim = 0x8, kHolds = 0x15C;  // bit 0: held until a race starts
constexpr uint32_t kHold = 0x120EE0;                                  // thiscall(on) on the car's sim

bool g_underway = false, g_away = false;  // away: the city has been left
std::optional<net_motion::Pose> g_place;

}  // namespace

namespace net_reload {

bool Underway() { return g_underway; }

void Loads() { g_away = true; }

void Expect(std::optional<net_motion::Pose> place) {
    g_underway = true;
    g_away = false;
    g_place = place;
}

void Now(X86Context& ctx) {
    const uint32_t config = R32(kGameConfig), next = R32(kGameConfigNext);
    if (!config || !next) return;
    net_motion::Pose here;
    Expect(LocalCar(here) ? std::optional(here) : std::nullopt);
    ThisCall(ctx, kCopyConfig, next, {config});
    LoadNextCity(ctx);
}

bool Tick(X86Context& ctx, uint32_t stage) {
    if (!g_underway) return false;
    if (stage == menus::kFrontEnd) g_underway = false;
    if (stage != kCityStage || !LocalPlayer()) g_away = true;
    net_motion::Pose car;
    if (!g_away || stage != kCityStage || !Online() || !LocalCar(car)) return false;
    g_underway = false;
    // the others are not waited for, so nobody will let the car go
    const uint32_t sim = R32(R32(LocalPlayer() + kPlayerCar) + kCarSim);
    if (city_parts::Filled(sim) && R32(sim + kHolds) & 1) ThisCall(ctx, kHold, sim, {0});
    if (g_place) PutLocalCar(ctx, *g_place);
    return true;
}

}  // namespace net_reload

// Waits for every computer of the session to be in the same state of loading: thiscall(state, wait). The others drive
// already, and after 45 seconds the game would leave the session
X86_EXTERN_FUNC(__imp__sub_001AD9D0);
X86_FUNC(sub_001AD9D0) {
    if (g_underway) return Return(ctx, 0, 2);
    __imp__sub_001AD9D0(ctx, base);
}
