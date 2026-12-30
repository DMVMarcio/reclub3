#include "game/net_room.h"

#include <cstdio>

#include "app/app.h"
#include "common/frame_parts.h"
#include "common/party.h"
#include "core/log.h"
#include "game/menus.h"
#include "game/net_activities.h"
#include "game/net_career.h"
#include "game/net_cars.h"
#include "game/net_events.h"
#include "game/net_garage.h"
#include "game/net_leads.h"
#include "game/net_menu.h"
#include "game/net_new_cars.h"
#include "game/net_npcs.h"
#include "game/net_rivals.h"
#include "game/net_session.h"
#include "game/net_start.h"

namespace xnet {
uint32_t RemotePeer();  // who the game's session talks to, as bytes in the order of the network
}

using namespace net_session;

namespace {

constexpr uint32_t kLobby = 38, kChooseCar = 47;  // screens

bool g_hosted = false;
uint32_t g_joined = 0;  // each is tried once for a session, so that a room left stays left

// whoever plays together is in a room together, also without having opened the panel
void FollowSession(uint32_t screen) {
    if (screen != kLobby && screen != kChooseCar && !Online()) {
        g_hosted = false;
        g_joined = 0;
        return;
    }
    if (party::Active()) {
        g_hosted = true;
        g_joined = xnet::RemotePeer();
        return;
    }
    if (Hosting()) {
        if (std::exchange(g_hosted, true)) return;
        party::Host(app::Get().bind_ip);
    } else if (const uint32_t peer = xnet::RemotePeer(); peer && peer != g_joined) {
        g_joined = peer;
        char address[16];
        std::snprintf(address, sizeof(address), "%u.%u.%u.%u", peer & 0xFF, peer >> 8 & 0xFF, peer >> 16 & 0xFF,
                      peer >> 24);
        party::Join(address);
    }
}

party::Presence Presence(uint32_t stage, uint32_t screen) {
    using enum party::Presence;
    if (stage == menus::kGarage) return Garage;
    if (stage == menus::kFrontEnd) return Menu;
    if (stage != kCityStage) return Loading;
    return screen ? Paused : Driving;
}

}  // namespace

namespace net_room {

void Tick(X86Context& ctx, uint32_t stage, uint32_t screen) {
    cost::Scope scope(cost::kTitle, frame_parts::kNetwork);
    FollowSession(screen);
    net_motion::Pose car;
    LocalCar(car);
    party::UpdateLocal(Presence(stage, screen), City(), car.pos);
    net_rivals::TellLevel(ctx);
    if (screen == kLobby) net_menu::KeepRivals(ctx);
    net_garage::Tick(ctx, stage);
    net_new_cars::Tick(ctx, screen);
    net_npcs::Tick(stage);
    net_career::Tick(ctx, stage, screen);
    net_events::Tick(ctx, stage, screen);
    net_leads::Tick(ctx, stage);
    net_activities::Tick(ctx, stage);
    net_start::Tick(ctx, stage);
    net_cars::Tick(ctx, stage);
}

}  // namespace net_room
