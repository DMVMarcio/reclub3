#include "game/net_start.h"

#include <algorithm>
#include <atomic>
#include <bit>

#include "common/net_motion.h"
#include "common/party.h"
#include "core/log.h"
#include "game/city_parts.h"
#include "game/menus.h"
#include "game/net_session.h"
#include "game/wide_picture.h"

using namespace net_session;
using menus::ThisCall;

namespace {

constexpr uint32_t kRaceState = 0x557EEC;  // +4 state, +8 seconds in it, +0x10 the race's, +0x40 the clock last seen
constexpr uint32_t kIntro = 2, kCountdown = 4, kDriving = 5;
constexpr uint32_t kSetState = 0x1C3B70;                    // thiscall(state) on it
constexpr uint32_t kClock = 0x20E150;                       // cdecl(): milliseconds
constexpr uint32_t kShowDisplays = 0x2BDB10;                // thiscall(shown, takes input) on [kPlayers]
constexpr uint32_t kDisplay = 0x58, kDisplayHidden = 0x60;  // of a player
constexpr uint32_t kRivalManager = 0x534074;                // +4 how many race
constexpr uint32_t kRivalsOver = 0x1254;                    // of a race: how many of them are at the finish

constexpr double kLongest = 26;        // seconds: whoever is not there by then starts later
constexpr unsigned kSteadyFrames = 3;  // seen of the city before it counts as loaded

bool g_in_race = false, g_holding = false, g_told = false;
uint32_t g_epoch = 0;
unsigned g_frames = 0;
double g_since = 0;
std::atomic<bool> g_waiting = false;

bool InRace() { return Online() && !OpenCity(); }

bool Loaded() {
    const uint32_t stage = R32(kStageMgr);
    return stage && !G<uint8_t>(stage + 8) && !wide_picture::Loading();
}

// A guest that loads the city after the host has sent that everybody drives never hears of it, and would go on with
// neither its display nor its map
void DriveInCity(X86Context& ctx) {
    const uint32_t race = R32(kRaceState), players = R32(kPlayers);
    if (!race || !Loaded()) return;
    const uint32_t state = R32(race + 4);
    if (state >= 1 && state < kDriving) ThisCall(ctx, kSetState, race, {kDriving});
    const uint32_t player = Player(LocalSlot());
    if (R32(race + 4) == kDriving && player && R32(player + kDisplay) && G<uint8_t>(player + kDisplayHidden))
        ThisCall(ctx, kShowDisplays, players, {1, 1});
}

void Release() {
    g_holding = false;
    if (g_waiting.exchange(false)) party::SetWaitStatus({});
}

void Begin() {
    g_frames = 0;
    g_told = false;
    g_since = net_motion::Now();
    const party::Room room = party::Snapshot();
    g_holding = party::Now().In() && party::Now().members > 1;
    if (!g_holding) return;
    const uint32_t launch = party::GetRaceSettings().launch_seq;
    g_epoch = room.barrier.epoch ? room.barrier.epoch : std::max(launch, 1u);
    if (room.state == party::State::Hosting) party::BeginRaceBarrier(g_epoch);
    g_waiting = true;
}

}  // namespace

namespace net_start {

bool Waiting() { return g_waiting.load(std::memory_order_relaxed); }

void Tick(X86Context& ctx, uint32_t stage) {
    const bool in_race = InRace() && stage == kCityStage;
    if (Online() && OpenCity() && stage == kCityStage) DriveInCity(ctx);
    if (in_race && !g_in_race) Begin();
    g_in_race = in_race;
    if (!g_holding) return;
    if (!in_race || !party::Active()) return Release();

    net_motion::Pose car;
    if (Loaded() && LocalCar(car)) g_frames++;
    const party::Room room = party::Snapshot();
    if (g_frames >= kSteadyFrames && !g_told) {
        g_told = true;
        g_epoch = std::max(g_epoch, room.barrier.epoch);
        party::ReportBarrierReady(g_epoch);
    }

    const uint8_t expected = room.barrier.expected_mask;
    const unsigned all = expected ? std::popcount(expected) : party::Now().members;
    const unsigned ready = std::popcount(uint8_t(room.barrier.ready_mask & expected));
    const bool go = room.barrier.released && room.barrier.epoch >= g_epoch;
    const double now = net_motion::Now(), waited = now - g_since;
    if ((go && now * 1000 >= double(room.barrier.go_at_local_ms)) || (all <= 1 && g_told) || waited >= kLongest) {
        Release();
        if (const uint32_t race = R32(kRaceState)) {  // from the start of its intro, with its clock at now
            if (R32(race + 4) != kIntro) ThisCall(ctx, kSetState, race, {kIntro});
            W32(race + 0x40, CallGuest(ctx, kClock, {}));
            G<float>(race + 8) = G<float>(race + 0x10) = 0;
        }
        LOGI("net_start: race %u starts, %u of %u ready after %.1f s", g_epoch, ready, all, waited);
        return;
    }
    party::SetWaitStatus({.active = true,
                          .ready = uint8_t(ready),
                          .total = uint8_t(all),
                          .seconds_left = uint8_t(std::max(kLongest - waited, 0.0) + 0.99),
                          .launching = go});
}

}  // namespace net_start

// Hook at 0x1C2350 (on_true = 0x1C2366): a network race shows its intro
bool KeepMultiplayerRaceIntro(X86Context&, uint8_t*) { return InRace(); }

// Hook at 0x25F04 (on_true = 0x2606E): the host goes to another race. The game says that it restarts this one, when
// the room has told already where everyone goes
bool RoomTellsOfRace(X86Context&, uint8_t*) { return party::Active(); }

// Hook at 0xD8980: the rivals count in the player's place, which the game only knows among people
void IncludeMultiplayerBotsInPos(X86Context& ctx, uint8_t*) {
    constexpr uint32_t kRacers = 0x8C;
    const uint32_t manager = R32(kRivalManager), rivals = manager ? R32(manager + 4) : 0;
    if (InRace() && ctx.esi && rivals <= 8) W32(ctx.esi + kRacers, R32(ctx.esi + kRacers) + rivals);
}

// Whether a player who is at the finish has won: thiscall(player). Among several people the game only asks whether one
// of them was faster, and gives the first place to the best of them behind any number of rivals
X86_EXTERN_FUNC(__imp__sub_001DF0A0);
X86_FUNC(sub_001DF0A0) {
    constexpr uint32_t kPlayer = 0x98, kPlayerSize = 0xB8, kHasWon = 0x5D;
    const uint32_t race = ctx.ecx, player = race + kPlayer + R32(ctx.esp + 4) * kPlayerSize;
    if (InRace() && !G<uint8_t>(player + kHasWon) && R32(race + kRivalsOver)) return Return(ctx, 0, 1);
    __imp__sub_001DF0A0(ctx, base);
}

// The race's intro is left out, as it is with more than one player: thiscall()
X86_EXTERN_FUNC(__imp__sub_001C2060);
X86_FUNC(sub_001C2060) {
    if (InRace()) return Return(ctx, 0, 0);
    __imp__sub_001C2060(ctx, base);
}

// The race's frame: thiscall(). A network race goes by the real clock, which the wait must not run
X86_EXTERN_FUNC(__imp__sub_001C3610);
X86_FUNC(sub_001C3610) {
    if (net_start::Waiting() && ctx.ecx) {
        W32(ctx.ecx + 0x40, CallGuest(ctx, kClock, {}));
        G<float>(ctx.ecx + 0x10) = 0;
        return Return(ctx, 0, 0);
    }
    __imp__sub_001C3610(ctx, base);
}

// The host's game tells a new state of the race: thiscall(state)
X86_EXTERN_FUNC(__imp__sub_001C22D0);
X86_FUNC(sub_001C22D0) {
    const uint32_t state = R32(ctx.esp + 4);
    if (net_start::Waiting() && (state == kCountdown || state == kDriving)) return Return(ctx, 0, 1);
    __imp__sub_001C22D0(ctx, base);
}
