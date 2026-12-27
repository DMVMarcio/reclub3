// Party activity lifecycle: reads local save eligibility, saves and restores each player's return point when
// launching an Arcade or Career activity from a shared drive, and enforces at-most-once per-save reward gating.
#include "game/net_activities.h"

#include <cmath>
#include <unordered_set>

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
constexpr uint32_t kCareerMgr = 0x557F0C;   // +0xC local save career data
constexpr uint32_t kPlayerRoot = 0x558814;  // [[p + 8] + 0x14] + 0x1C + 0x34 -> car Vec3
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
bool g_last_return_flag = false;
net_activities::ReturnState g_return{};
std::unordered_set<uint32_t> g_applied_activities;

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

// Hook at 0x1CD7EC (on_true = 0x1CD7F5): allow Career street world (red/yellow/tournament markers and roaming
// Hookmen rivals) to instantiate in multiplayer for cities unlocked in the local save.
bool AllowMultiplayerCareerWorld(X86Context& ctx, uint8_t*) {
    if (!IsNetworkGame() || !party::GetOptions().shared_npcs) return false;
    const uint32_t obj = R32(ctx.esp + 0x24);
    if (!obj || !R32(kCareerMgr) || !CityUnlockedLocally(CurrentCity())) return false;
    LOGI("net_activities: enabling Career street markers and roaming rivals (Hookmen) in multiplayer");
    return true;
}

// Hook at 0x1CD816 (on_true = 0x1CD81F): attach local Career save and spawn markers/Hookmen even when rules != 2.
bool AllowMultiplayerCareerMarkers(X86Context&, uint8_t*) {
    return IsNetworkGame() && party::GetOptions().shared_npcs && R32(kCareerMgr) != 0 &&
           CityUnlockedLocally(CurrentCity());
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

void Tick(X86Context& ctx, uint32_t stage, uint32_t screen) {
    if (!party::Active()) {
        g_last_activity_id = 0;
        g_last_return_flag = false;
        g_return = {};
        return;
    }

    const party::Room room = party::Snapshot();
    const auto& act = room.activity;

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
