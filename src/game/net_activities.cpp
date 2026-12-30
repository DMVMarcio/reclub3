#include "game/net_activities.h"

#include <set>
#include <string>

#include "common/net_words.h"
#include "common/party.h"
#include "common/party_career.h"
#include "core/log.h"
#include "game/menus.h"
#include "game/net_career.h"
#include "game/net_menu.h"
#include "game/net_session.h"

using namespace net_session;
using menus::ThisCall;

namespace {

constexpr uint32_t kToLobby = 0x18C1B0;  // thiscall() on the pause menu
constexpr uint32_t kPauseMenu = 0x28;    // in menus::All()
constexpr double kEcho = 5;              // seconds in which the room's word for the lobby is the answer to our own

bool g_joined = false;        // what the room had done before is not for the player who comes in
uint32_t g_lobby = 0;         // the last of the room's ways back to it that was followed
uint32_t g_command = 0;       // the same of its orders
uint32_t g_won = 0;           // the race that the player here has won, whose prize the game itself gives
std::set<uint32_t> g_prizes;  // races whose prize has been given, or was not for this save
double g_left = -kEcho;       // when the host here went back to the lobby
bool g_following = false;

std::string PlayerNumber(uint8_t slot) { return std::to_string(slot + 1); }

bool FollowToLobby(X86Context& ctx, uint32_t stage) {
    const uint32_t menus = menus::All(), pause = menus ? R32(menus + kPauseMenu) : 0;
    if (net_motion::Now() - g_left < kEcho || !Online() || stage != kCityStage || !pause) return false;
    party::PostNotice(net_words::Get(net_words::ToLobby), net_words::Get(net_words::ToLobbyText));
    LOGI("net_activities: to the lobby with the host");
    g_following = true;
    ThisCall(ctx, kToLobby, pause, {});
    g_following = false;
    return true;
}

bool Obey(X86Context& ctx, const party::Room& room) {
    const party::CareerCommand& order = room.career_cmd;
    switch (order.kind) {
        case party::CareerCmdKind::LaunchEvent:
            return party_career::CanStart(room, order.city, order.event_id).yes &&
                   net_career::Launch(ctx, order.city, order.event_id, order.race_idx);
        case party::CareerCmdKind::ReturnToCity:
            party::PostNotice(net_words::Get(net_words::ToCity), net_words::Get(net_words::ToCityText));
            return net_career::GoToCity(ctx, order.city);
        case party::CareerCmdKind::ChangeCity:
            return order.city < 4 && order.city != City() && room.shared_cities_mask >> order.city & 1 &&
                   net_career::GoToCity(ctx, order.city);
        default:
            return false;
    }
}

// A race that anyone of the room has won is won for all, by the career's own report of a result: its money, cars and
// what follows are in every save that has the city.
void GivePrize(X86Context& ctx, const party::ActiveActivity& race) {
    if (!race.id || race.kind != party::ActivityKind::CareerRace || !race.party_won) return;
    if (!Online() || !net_menu::IsCareerSession() || !g_prizes.insert(race.id).second) return;
    using namespace net_words;
    const std::string winner = PlayerNumber(race.winner_slot);
    int32_t cash = 0;
    if (!net_career::CityOpen(race.city) || !net_career::Prize(ctx, uint16_t(race.event_id), g_won == race.id, cash)) {
        party::PostNotice(Get(TeamWon), With(TeamWonLocked, {winner}), false);
        return;
    }
    LOGI("net_activities: race %u won by player %u, %d in this save", race.event_id, race.winner_slot + 1, cash);
    party::PostNotice(Get(TeamWon),
                      cash ? With(TeamWonPrize, {winner, std::to_string(cash)}) : With(TeamWonText, {winner}));
}

}  // namespace

namespace net_activities {

void Tick(X86Context& ctx, uint32_t stage) {
    if (!party::Active()) {
        g_joined = false;
        return;
    }
    const party::Room room = party::Snapshot();
    if (!g_joined) {
        // a guest knows its own place once the host has told what there is
        if (room.state == party::State::Joined && !room.local) return;
        g_joined = true;
        g_lobby = room.lobby_seq;
        g_command = room.career_cmd.seq;
        g_won = 0;
        g_prizes.clear();
        if (room.activity.party_won) g_prizes.insert(room.activity.id);
    }
    if (room.lobby_seq != g_lobby) {
        g_lobby = room.lobby_seq;
        if (FollowToLobby(ctx, stage)) return;
    }
    // an order that comes while the city loads waits for it
    if (room.career_cmd.seq != g_command && stage == kCityStage) {
        g_command = room.career_cmd.seq;
        if (Online() && Obey(ctx, room)) return;
    }
    GivePrize(ctx, room.activity);
}

}  // namespace net_activities

// Back to the lobby, from the pause menu or after a race: thiscall(). The host takes everybody along
X86_EXTERN_FUNC(__imp__sub_0018C1B0);
X86_FUNC(sub_0018C1B0) {
    if (!g_following && Online() && party::Now().state == party::State::Hosting) {
        g_left = net_motion::Now();
        party::ReturnToLobby();
    }
    __imp__sub_0018C1B0(ctx, base);
}

// A race is over for the player here: thiscall(result), 0 for the first place. Only one of the career counts for it
X86_EXTERN_FUNC(__imp__sub_001D1810);
X86_FUNC(sub_001D1810) {
    if (!Online() || OpenCity()) return __imp__sub_001D1810(ctx, base);
    const uint32_t result = R32(ctx.esp + 4), rules = R32(kGameRules);
    const bool career = net_menu::IsCareerSession(), won = result == 0;
    const uint32_t race = party::Active() ? party::Snapshot().activity.id : 0;
    if (career && won) g_won = race;
    // Only the career counts a result, and a network game goes by other rules. A race that is lost is left to the
    // others of the room, who may win it yet
    W32(kGameRules, career && won && net_career::Counts() ? 2 : 1);
    __imp__sub_001D1810(ctx, base);
    W32(kGameRules, rules);
    if (!career || !party::Active()) return;
    party::ReportActivityResult(race, true, won, uint8_t(result + 1), true, net_menu::ActiveCareerEventId());
}
