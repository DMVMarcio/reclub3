#include "game/net_new_cars.h"

#include <array>
#include <cstring>
#include <string>

#include "common/net_words.h"
#include "common/party.h"
#include "game/city_parts.h"
#include "game/net_reload.h"
#include "game/net_session.h"
#include "game/wide_picture.h"

using namespace net_session;

namespace {

bool g_joined = false;
std::array<uint32_t, party::kCapacity> g_seen{};
int g_waiting = -1;  // whose car is not shown yet

}  // namespace

namespace net_new_cars {

int Take(uint32_t config, uint32_t local_slot) {
    if (!config || !party::Active()) return -1;
    const party::Room room = party::Snapshot();
    int changed = -1;
    for (unsigned i = 0; i < party::kCapacity; i++) {
        const party::VehicleSync& car = room.vehicles[i];
        if (!g_joined) g_seen[i] = car.seq;  // of a game before this one
        if (!car.valid || car.seq == g_seen[i]) continue;
        g_seen[i] = car.seq;
        if (i == room.local || car.game_slot >= kSlots || car.game_slot == local_slot) continue;
        const uint32_t to = R32(config + kCars + car.game_slot * kCarStride);
        if (!city_parts::Filled(to) || !std::memcmp(HostPtr(to), car.data.data(), kCarSize)) continue;
        std::memcpy(HostPtr(to), car.data.data(), kCarSize);
        G<uint8_t>(kUseArcade + car.game_slot) = car.use_arcade;
        G<int16_t>(kSelectedCar + car.game_slot * 2) = car.sel_car;
        changed = int(i);
    }
    g_joined = true;
    return changed;
}

void Tick(X86Context& ctx, uint32_t screen) {
    if (!party::Active()) {
        g_joined = false;
        g_waiting = -1;
        return;
    }
    if (!Online()) return;
    if (const int changed = Take(R32(kGameConfig), LocalSlot()); changed >= 0) g_waiting = changed;
    if (g_waiting < 0 || wide_picture::Loading() || net_reload::Underway()) return;
    if (!OpenCity() || !party::g_show_new_cars) {
        g_waiting = -1;  // the next load shows it
        return;
    }
    if (screen) return;
    party::PostNotice(net_words::With(net_words::NewCar, {std::to_string(g_waiting + 1)}),
                      net_words::Get(net_words::NewCarText));
    g_waiting = -1;
    net_reload::Now(ctx);
}

}  // namespace net_new_cars
