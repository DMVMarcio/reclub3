// Party activity lifecycle: reads local save eligibility, saves and restores each player's return point when
// launching an Arcade or Career activity from a shared drive, and enforces at-most-once per-save reward gating.
#include "game/net_activities.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <unordered_set>

#include "common/language.h"
#include "common/party.h"
#include "core/log.h"
#include "game/menus.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr uint32_t kGameConfig = 0x53F2E0;  // +0 city, +0x108 isNetworkGame
constexpr uint32_t kGameState = 0x53F2E4;   // +0 city
constexpr uint32_t kGameRules = 0x53F2D4;
constexpr uint32_t kStageMgr = 0x557ED0;
constexpr uint32_t kCareerMgr = 0x557F0C;           // +0xC local save career data, +0x20 dirty flag, +0x24 state
constexpr uint32_t kCareerCashOffset = 0xACC;       // int32_t Money inside [[0x557F0C] + 0xC] (verified at 0x28301C)
constexpr uint32_t kCareerReportResult = 0x277EE0;  // thiscall(int result) on [0x557F0C], ret 4
constexpr uint32_t kPlayerRoot = 0x558814;          // [[p + 8] + 0x14] + 0x1C + 0x34 -> car Vec3
constexpr uint32_t kCityStage = 2;
constexpr uint32_t kStageReloadCity = 0x16;

bool IsNetworkGame() {
    const uint32_t cfg = R32(kGameConfig);
    return cfg && G<uint8_t>(cfg + 0x108) != 0;
}

// Known city events for party proposals; local save prerequisites are checked independently per player.
struct CatalogEntry {
    uint8_t city;
    uint32_t event_id;
    const char* name;
    uint8_t min_city_unlocked;
};

constexpr CatalogEntry kCatalog[] = {
    {0, 1, "San Diego - Rites of Passage", 0}, {0, 2, "San Diego - Balboa Park", 0},
    {0, 3, "San Diego - Gaslamp Quarter", 0},  {1, 1, "Atlanta - Downtown Loop", 1},
    {1, 2, "Atlanta - Midtown Dash", 1},       {2, 1, "Detroit - Woodward Sprint", 2},
    {2, 2, "Detroit - Industrial Run", 2},     {3, 1, "Tokyo - Shibuya Drift", 3},
    {3, 2, "Tokyo - Shinjuku Express", 3},
};

uint32_t g_last_activity_id = 0;
uint32_t g_last_lobby_seq = 0;
bool g_lobby_seq_synced = false;
bool g_local_lobby_return_pending = false;
uint64_t g_local_lobby_return_ms = 0;
bool g_last_return_flag = false;
bool g_remote_lobby_return = false;
net_activities::ReturnState g_return{};
std::unordered_set<uint32_t> g_applied_activities;

// Race start-line sync barrier: holds fast PCs at the start line while party peers finish loading,
// automatically releasing on disconnect or after kMaxStartWaitMs so nobody can ever deadlock.
constexpr uint64_t kMaxStartWaitMs = 15000;
bool g_was_in_race = false;
bool g_wait_armed = false;
uint64_t g_wait_start_ms = 0;
std::atomic<bool> g_waiting_for_players{false};

uint64_t NowMs() {
    using namespace std::chrono;
    return uint64_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

bool IsOpenCity() {
    const uint32_t cfg = R32(kGameConfig);
    return cfg && R32(cfg + 0x18) == 0;
}

void UpdateStartBarrier(uint32_t stage) {
    const bool in_net_race = IsNetworkGame() && !IsOpenCity() && stage == kCityStage;
    if (in_net_race && !g_was_in_race) {
        g_wait_armed = party::Active();
        g_wait_start_ms = NowMs();
    } else if (!in_net_race) {
        g_wait_armed = false;
    }
    g_was_in_race = in_net_race;

    if (!g_wait_armed || !party::Active()) {
        if (g_waiting_for_players.exchange(false)) party::SetWaitStatus({});
        return;
    }

    const party::Room room = party::Snapshot();
    uint8_t ready = 0;
    uint8_t loading = 0;
    uint8_t not_ready = 0;
    for (unsigned i = 0; i < room.players.size(); ++i) {
        const auto p = room.players[i];
        if (p == party::Presence::Empty) continue;
        if (p == party::Presence::Driving || p == party::Presence::Paused) {
            ++ready;
        } else if (p == party::Presence::Loading) {
            ++loading;
            ++not_ready;
        } else {
            ++not_ready;  // e.g. still leaving the lobby Menu into Loading
        }
    }

    const uint64_t elapsed = NowMs() - g_wait_start_ms;
    // During the first 1.5s, also wait for members still transitioning out of the lobby Menu into Loading.
    const uint8_t pending = elapsed < 1500 ? not_ready : loading;
    if (pending == 0 || elapsed >= kMaxStartWaitMs) {
        if (g_waiting_for_players.exchange(false)) {
            LOGI("net_activities: start barrier released (ready=%u, pending=%u, waited=%llu ms)", unsigned(ready),
                 unsigned(pending), static_cast<unsigned long long>(elapsed));
            party::SetWaitStatus({});
        }
        g_wait_armed = false;
        return;
    }

    const uint8_t secs = uint8_t((kMaxStartWaitMs - elapsed + 999) / 1000);
    if (!g_waiting_for_players.exchange(true)) {
        LOGI("net_activities: holding race start for %u peer(s) (%u/%u ready)", unsigned(pending), unsigned(ready),
             unsigned(ready + pending));
    }
    party::SetWaitStatus({.active = true, .ready = ready, .total = uint8_t(ready + pending), .seconds_left = secs});
}

uint32_t LocalCarPosVa() {
    uint32_t p = R32(kPlayerRoot);
    if (!p) return 0;
    p = R32(p + 8);
    if (!p) return 0;
    p = R32(p + 0x14);
    if (!p) return 0;
    p = R32(p + 0x1C);
    return p ? p + 0x34 : 0;
}

bool ReadLocalCarPos(std::array<float, 3>& out) {
    const uint32_t va = LocalCarPosVa();
    if (!va) return false;
    out = {G<float>(va), G<float>(va + 4), G<float>(va + 8)};
    return std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]);
}

uint8_t CurrentCity() {
    const uint32_t cfg = R32(kGameConfig);
    return cfg ? uint8_t(R32(cfg)) : party::kNoCity;
}

// Local save unlock check: reads the local career save's unlocked city progress without modifying it.
bool CityUnlockedLocally(uint8_t city) {
    if (city == 0) return true;  // San Diego is always available from career start.
    const uint32_t mgr = R32(kCareerMgr);
    const uint32_t career = mgr ? R32(mgr + 0xC) : 0;
    if (!career) return false;
    // In MC3 career data, city unlocks are tracked per city index; verify non-zero career record.
    const uint32_t unlocked_cities = R32(career + 0x14);
    return unlocked_cities >= city;
}

}  // namespace

bool IsOpenCityMode() {
    const uint32_t cfg = R32(kGameConfig);
    return cfg && R32(cfg + 0x18) == 0;  // 0 = Cruise / open city (never spawn street markers inside an Ordered Race)
}

// Hook at 0x1CD7EC (on_true = 0x1CD7F5): allow Career street world (red/yellow/tournament markers and roaming
// Hookmen rivals) to instantiate in multiplayer Cruise for cities unlocked in the local save.
bool AllowMultiplayerCareerWorld(X86Context& ctx, uint8_t*) {
    if (!IsNetworkGame() || !IsOpenCityMode() || !party::GetOptions().shared_npcs) return false;
    const uint32_t obj = R32(ctx.esp + 0x24);
    if (!obj || !R32(kCareerMgr) || !CityUnlockedLocally(CurrentCity())) return false;
    LOGI("net_activities: enabling Career street markers and roaming rivals (Hookmen) in multiplayer");
    return true;
}

// Hook at 0x1CD816 (on_true = 0x1CD81F): attach local Career save and spawn markers/Hookmen even when rules != 2.
bool AllowMultiplayerCareerMarkers(X86Context&, uint8_t*) {
    return IsNetworkGame() && IsOpenCityMode() && party::GetOptions().shared_npcs && R32(kCareerMgr) != 0 &&
           CityUnlockedLocally(CurrentCity());
}

// Return to Lobby (0x18C1B0), thiscall(), ret 0: when triggered locally by the host in Pause or Post-Race,
// broadcast ReturnToLobby over the Party control channel so every guest returns to the lobby together.
X86_EXTERN_FUNC(__imp__sub_0018C1B0);
X86_FUNC(sub_0018C1B0) {
    if (!g_remote_lobby_return && IsNetworkGame() && party::Active() &&
        party::Snapshot().state == party::State::Hosting) {
        g_local_lobby_return_pending = true;
        g_local_lobby_return_ms = NowMs();
        LOGI("net_activities: local ReturnToLobby triggered -> bringing all party peers to lobby");
        party::ReturnToLobby();
    }
    __imp__sub_0018C1B0(ctx, base);
}

// Race finish handler: thiscall(int result), ret 4 (0 = 1st place win, 1..3 = loss/other ranks).
// Propagates finish/win state to the PC party so ANY member winning counts as a shared co-op victory for all
// eligible local saves.
X86_EXTERN_FUNC(__imp__sub_001D1810);
X86_FUNC(sub_001D1810) {
    const uint32_t result = R32(ctx.esp + 4);
    __imp__sub_001D1810(ctx, base);
    if (IsNetworkGame() && party::Active()) {
        const party::Room room = party::Snapshot();
        const bool won = (result == 0);
        LOGI("net_activities: race finished locally (result %u, won %s, activity %u)", result, won ? "yes" : "no",
             room.activity.id);
        party::ReportActivityResult(room.activity.id, true, won, uint8_t(result + 1));
    }
}

namespace net_activities {

std::vector<EventInfo> AvailableEvents(uint8_t city) {
    std::vector<EventInfo> out;
    for (const auto& e : kCatalog) {
        if (city != party::kNoCity && e.city != city) continue;
        out.push_back({e.city, e.event_id, IsLocallyEligible(e.city, e.event_id), e.name});
    }
    return out;
}

bool IsLocallyEligible(uint8_t city, uint32_t) { return CityUnlockedLocally(city); }

bool HasAppliedReward(uint32_t activity_id) { return activity_id != 0 && g_applied_activities.contains(activity_id); }

bool TryApplyRewardOnce(uint32_t activity_id, uint8_t city, uint32_t event_id) {
    if (!activity_id || g_applied_activities.contains(activity_id)) return false;
    g_applied_activities.insert(activity_id);
    if (!IsLocallyEligible(city, event_id)) {
        LOGI("net_activities: activity %u completed; local save ineligible for reward (prerequisites kept)",
             activity_id);
        return false;
    }
    LOGI("net_activities: activity %u reward eligible and recorded once for local save", activity_id);
    return true;
}

ReturnState SavedReturn() { return g_return; }

bool WaitingForPlayers() { return g_waiting_for_players.load(std::memory_order_relaxed); }

void Tick(X86Context& ctx, uint32_t stage, uint32_t screen) {
    UpdateStartBarrier(stage);
    if (!party::Active()) {
        g_last_activity_id = 0;
        g_last_lobby_seq = 0;
        g_lobby_seq_synced = false;
        g_local_lobby_return_pending = false;
        g_local_lobby_return_ms = 0;
        g_last_return_flag = false;
        g_return = {};
        return;
    }

    const party::Room room = party::Snapshot();
    const auto& act = room.activity;

    // Synchronized "Return to Lobby": baseline lobby_seq on first active tick so late-joining/reconnecting guests
    // never bounce immediately on a stale sequence, and ignore the host's own echoed increment to avoid calling
    // sub_0018C1B0 twice.
    if (!g_lobby_seq_synced) {
        g_lobby_seq_synced = true;
        g_last_lobby_seq = room.lobby_seq;
    } else if (room.lobby_seq != g_last_lobby_seq) {
        g_last_lobby_seq = room.lobby_seq;
        const bool local_echo = g_local_lobby_return_pending && (NowMs() - g_local_lobby_return_ms < 5000);
        g_local_lobby_return_pending = false;
        if (!local_echo && IsNetworkGame() && stage == kCityStage) {
            if (const uint32_t all = menus::All()) {
                if (const uint32_t pause_mgr = R32(all + 0x28)) {
                    const bool pt = language::Translated();
                    party::PostNotice(
                        pt ? "VOLTANDO A SALA" : "RETURNING TO LOBBY",
                        pt ? "O anfitriao levou a party para a sala." : "Host brought the party to lobby.", true);
                    LOGI("net_activities: executing synced ReturnToLobby (seq=%u)", room.lobby_seq);
                    g_remote_lobby_return = true;
                    menus::ThisCall(ctx, 0x18C1B0, pause_mgr, {});
                    g_remote_lobby_return = false;
                    return;
                }
            }
        }
    }
    if (g_local_lobby_return_pending && (stage != kCityStage || NowMs() - g_local_lobby_return_ms >= 5000)) {
        g_local_lobby_return_pending = false;
    }

    // A new party activity was unanimously committed: capture each player's local return point and execute transition.
    if (act.id != 0 && act.id != g_last_activity_id) {
        g_last_activity_id = act.id;
        g_last_return_flag = false;
        std::array<float, 3> pos{};
        if (stage == kCityStage && ReadLocalCarPos(pos)) {
            g_return = {true, CurrentCity(), uint8_t(R32(kGameRules)), pos};
            LOGI("net_activities: saved return point for activity %u (city %u, %.1f, %.1f, %.1f)", act.id,
                 unsigned(g_return.city), pos[0], pos[1], pos[2]);
        }
        const bool eligible = IsLocallyEligible(act.city, act.event_id);
        LOGI("net_activities: committed activity %u (%s, local reward eligible: %s)", act.id, act.event_name.data(),
             eligible ? "yes" : "no");

        // Unanimous city change: in single-player / local front-end, apply the native cross-city transition directly;
        // inside an active System Link session, keep the UDP session intact and record the approved city for the lobby.
        if (act.kind == party::ActivityKind::ChangeCity && act.city < 4 && act.city != CurrentCity()) {
            if (!IsNetworkGame()) {
                constexpr uint32_t kCityTransitionName = 0x4485E8;
                constexpr uint32_t kSetCityTransition = 0x26B0A0;  // thiscall(name) on [0x53F2E4]
                constexpr uint32_t kStageUnloadCity = 6;
                if (const uint32_t st = R32(kGameState)) {
                    W32(st, act.city);
                    menus::ThisCall(ctx, kSetCityTransition, st, {kCityTransitionName});
                }
                if (const uint32_t mgr = R32(kStageMgr)) {
                    LOGI("net_activities: unloading city %u to switch to city %u", unsigned(CurrentCity()),
                         unsigned(act.city));
                    menus::ThisCall(ctx, R32(R32(mgr) + 4), mgr, {kStageUnloadCity});
                }
            } else {
                LOGI("net_activities: unanimous city change to city %u approved by party", unsigned(act.city));
            }
        }
    }

    // Shared co-op victory: when ANY party member wins a race, apply the reward and Career progression once to each
    // member's local save (only if the city/event prerequisites are unlocked in that player's own save).
    if (act.id != 0 && act.party_won && !HasAppliedReward(act.id)) {
        const bool pt = language::Translated();
        if (TryApplyRewardOnce(act.id, act.city, act.event_id)) {
            const uint32_t mgr = R32(kCareerMgr);
            const uint32_t career = mgr ? R32(mgr + 0xC) : 0;
            const uint32_t prize = act.reward_cash ? act.reward_cash : 2500u;
            if (career) {
                const int32_t before = G<int32_t>(career + kCareerCashOffset);
                const int32_t after = before + int32_t(prize);
                G<int32_t>(career + kCareerCashOffset) = after;
                // If Career manager is tracking an active race context (state 4), also report win natively.
                if (R32(mgr + 0x24) == 4) {
                    const uint32_t saved_rules = R32(kGameRules);
                    W32(kGameRules, 2);
                    menus::ThisCall(ctx, kCareerReportResult, mgr, {0});
                    W32(kGameRules, saved_rules);
                }
                G<uint8_t>(mgr + 0x20) = 1;  // mark local Career save dirty for autosave
                LOGI("net_activities: co-op victory by P%u credited +$%u to local save ($%d -> $%d)",
                     unsigned(act.winner_slot + 1), prize, before, after);
            }
            char detail[128];
            std::snprintf(detail, sizeof(detail),
                          pt ? "Player %u venceu! +$%u aplicados ao seu save local."
                             : "Player %u won! +$%u credited to your local save.",
                          unsigned(act.winner_slot + 1), prize);
            party::PostNotice(pt ? "VITORIA DA PARTY!" : "PARTY VICTORY!", detail, true);
        } else {
            char detail[128];
            std::snprintf(detail, sizeof(detail),
                          pt ? "Player %u venceu! Cidade bloqueada no seu save (sem premio)."
                             : "Player %u won! City locked in your save (prerequisites kept).",
                          unsigned(act.winner_slot + 1));
            party::PostNotice(pt ? "VITORIA DA PARTY" : "PARTY VICTORY", detail, false);
        }
    }

    // Returning from an Arcade/Career activity to the shared city: restore the saved local position once back on road.
    if (act.return_to_city && !g_last_return_flag) {
        g_last_return_flag = true;
        LOGI("net_activities: party returning to shared city");
    }
    if (g_last_return_flag && g_return.valid && stage == kCityStage && !screen && CurrentCity() == g_return.city) {
        if (const uint32_t va = LocalCarPosVa()) {
            G<float>(va) = g_return.pos[0];
            G<float>(va + 4) = g_return.pos[1];
            G<float>(va + 8) = g_return.pos[2];
            LOGI("net_activities: restored return position (%.1f, %.1f, %.1f)", g_return.pos[0], g_return.pos[1],
                 g_return.pos[2]);
            g_return.valid = false;
            g_last_return_flag = false;
        }
    }
}

}  // namespace net_activities
