// Co-op Career campaign progression, synchronized race start barrier (Pause -> Intro Cutscene -> 3-2-1 -> GO),
// strict Arcade vs Career reward isolation, and synchronized Return-to-Lobby / Career race transitions.
#include "game/net_activities.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <unordered_set>

#include "common/language.h"
#include "common/party.h"
#include "core/log.h"
#include "game/city_parts.h"
#include "game/menus.h"
#include "game/net_menu.h"
#include "game/wide_picture.h"
#include "xdk/hle.h"

using namespace kernel;
using menus::ThisCall;

namespace {

constexpr uint32_t kGameConfig = 0x53F2E0;      // active GameConfig (+0 city, +0x18 mode, +0x108 isNetworkGame)
constexpr uint32_t kGameConfigNext = 0x53F2E4;  // next GameConfig (copied to kGameConfig on Stage 6)
constexpr uint32_t kGameRules = 0x53F2D4;       // 1 = arcade/net, 2 = career, 3 = menu, 5 = garage
constexpr uint32_t kUseArcade = 0x53F2FC;       // byte[8]
constexpr uint32_t kSelectedCar = 0x53F2FE;     // int16[8]
constexpr uint32_t kStageMgr = 0x557ED0;        // +4 stage (2 = city, 4 = loading, 7 = front end)
constexpr uint32_t kCityDb = 0x557EE4;          // city database array (stride 0x50, +0x18 race names ptr)
constexpr uint32_t kRaceState = 0x557EEC;       // +4 state (2=Intro, 3=Pre, 4=Countdown, 5=Racing), +8 timer, +0x40 ms
constexpr uint32_t kCareerMgr = 0x557F0C;       // +0xC mcCareerData, +0x20 dirty, +0x24 state, +0x2C nextState
constexpr uint32_t kPlayerRoot = 0x558814;      // +8 player[0..7]
constexpr uint32_t kNetManager = 0x557EFC;      // +0x10 local_id, +0x18 host_id
constexpr uint32_t kCareerCashOffset = 0xACC;   // int32_t cash inside [[0x557F0C] + 0xC]
constexpr uint32_t kAiVehBlockOff = 0x274;      // 8 * 0x2C bytes of AI opponent vehicle specs

// Menu list helpers for Post-Race "Return to Career Cruise" row.
constexpr uint32_t kMenuListOff = 0xFC;
constexpr uint32_t kAddRow = 0x348BE0;      // thiscall(row, 0, kind, action[4]) on list
constexpr uint32_t kSetRowText = 0x348D70;  // thiscall(row, column, wide text) on list
constexpr uint32_t kStepMethod = 0x18DB10;  // custom row dispatcher in options_menu.cpp

// Verified guest Career & RaceState functions.
constexpr uint32_t kFnGetTimeMs = 0x20E150;        // cdecl(), returns wall-clock ms used by RaceState 0x1C3610
constexpr uint32_t kFnRaceSetState = 0x1C3B70;     // thiscall(int state) on [0x557EEC], ret 4
constexpr uint32_t kFnShowAllHuds = 0x2BDB10;      // thiscall(bool show_hud, bool enable_input) on [0x558814], ret 8
constexpr uint32_t kFnIsCityUnlocked = 0x289CE0;   // thiscall(int city) on [[career]+0xC], ret 4
constexpr uint32_t kFnCareerTotalDone = 0x27DC20;  // thiscall(int series=-1) on mcCareerData, ret 4
constexpr uint32_t kFnCareerStartEvt = 0x277990;   // thiscall(uint16 event_id) on mcCareerMgr, ret 4
constexpr uint32_t kFnCareerPrepRace = 0x277AE0;   // thiscall(uint16 event_id) on mcCareerMgr, ret 4
constexpr uint32_t kFnCareerReportRes = 0x277EE0;  // thiscall(int result) on mcCareerMgr, ret 4
constexpr uint32_t kFnFindRaceEvt = 0x27EFF0;      // thiscall(uint16 event_id) on mcCareerData -> idx or -1, ret 4
constexpr uint32_t kFnGetRaceEvt = 0x27F010;       // thiscall(int idx) on mcCareerData -> entry*, ret 4
constexpr uint32_t kFnFindTournEvt = 0x27F0B0;     // thiscall(uint16 event_id) on mcCareerData -> idx or -1, ret 4
constexpr uint32_t kFnTournCurRace = 0x283370;     // thiscall(int tourn_idx) on mcCareerData -> race_idx, ret 4
constexpr uint32_t kFnSetupRaceCfg = 0x26B8E0;     // thiscall(int city, int race_idx) on GameConfig, ret 8
constexpr uint32_t kFnSetAllAiVeh = 0x26B110;      // thiscall(int veh_id) on GameConfig, ret 4
constexpr uint32_t kFnLookupText = 0xEA750;        // thiscall(const char* key) on 0x507E08, ret 4
constexpr uint32_t kTextTable = 0x507E08;

constexpr uint32_t kCityStage = 2;
constexpr uint32_t kStageUnload = 8;
constexpr uint32_t kStageLoadCity = 6;
constexpr uint32_t kCfgSize = 0x3E0;
constexpr uint32_t kVehicleStride = 0x108;
constexpr uint32_t kPlayerStride = 0x2C;
constexpr uint32_t kMaxPlayers = 8;

// Start-line sync barrier state.
constexpr uint64_t kMaxStartWaitMs = 26000;
bool g_was_in_race = false;
bool g_barrier_holding = false;
bool g_barrier_sent_ready = false;
uint32_t g_barrier_epoch = 0;
uint32_t g_city_ready_frames = 0;
uint64_t g_wait_start_ms = 0;
std::atomic<bool> g_waiting_for_players{false};

// Party activity, lobby return, and Co-op Career sync state.
uint32_t g_last_activity_id = 0;
uint32_t g_last_lobby_seq = 0;
bool g_lobby_seq_synced = false;
bool g_local_lobby_return_pending = false;
uint64_t g_local_lobby_return_ms = 0;
bool g_last_return_flag = false;
bool g_remote_lobby_return = false;
uint32_t g_last_career_cmd_seq = 0;
bool g_career_cmd_synced = false;
bool g_in_synced_career_launch = false;
uint64_t g_last_beacon_propose_ms = 0;
uint32_t g_local_native_win_activity = 0;
uint64_t g_last_career_scan_ms = 0;
uint8_t g_local_unlocked_cities = 1;
net_activities::ReturnState g_return{};
std::unordered_set<uint32_t> g_applied_activities;

std::mutex g_events_lock;
std::vector<net_activities::EventInfo> g_cached_events;

uint64_t NowMs() {
    using namespace std::chrono;
    return uint64_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

bool IsNetworkGame() {
    const uint32_t cfg = R32(kGameConfig);
    return cfg && G<uint8_t>(cfg + 0x108) != 0;
}

bool IsOpenCityMode() {
    const uint32_t cfg = R32(kGameConfig);
    if (!cfg) return false;
    const uint32_t mode = R32(cfg + 0x18);
    return mode == 0 || mode == 1;  // 0 = Arcade Cruise, 1 = CareerCruiseMode
}

uint8_t CurrentCity() {
    const uint32_t cfg = R32(kGameConfig);
    return cfg ? uint8_t(R32(cfg)) : party::kNoCity;
}

uint32_t LocalCarPosVa() {
    const uint32_t root = R32(kPlayerRoot);
    if (!root) return 0;
    const uint32_t cfg = R32(kGameConfig);
    const uint32_t local = (cfg && G<uint8_t>(cfg + 0x108)) ? std::min<uint32_t>(R32(cfg + 0x3D8), 7u) : 0u;
    uint32_t p = R32(root + 8 + local * 4);
    if (!city_parts::Filled(p)) p = R32(root + 8);
    if (!city_parts::Filled(p)) return 0;
    p = R32(p + 0x14);
    if (!city_parts::Filled(p)) return 0;
    p = R32(p + 0x1C);
    return city_parts::Filled(p) ? p + 0x34 : 0;
}

bool ReadLocalCarPos(std::array<float, 3>& out) {
    const uint32_t va = LocalCarPosVa();
    if (!va) return false;
    out = {G<float>(va), G<float>(va + 4), G<float>(va + 8)};
    return std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]);
}

// Snapshot and restore the System Link network fields of kGameConfig across Career race/city transitions
// (same technique proven in net_garage.cpp) so System Link never disconnects when entering/exiting a Career race.
struct NetConfigKeep {
    bool valid = false;
    uint32_t max_players = 1;
    uint32_t local_slot = 0;
    uint8_t is_net = 0;
    uint8_t net_flag_109 = 0;
    std::array<std::array<uint8_t, kVehicleStride>, kMaxPlayers> vehicles{};
    std::array<bool, kMaxPlayers> has_vehicle{};
    std::array<uint8_t, kMaxPlayers> use_arcade{};
    std::array<int16_t, kMaxPlayers> sel_words{};
};

NetConfigKeep CaptureNetFields(uint32_t cfg) {
    NetConfigKeep k{};
    if (!cfg || G<uint8_t>(cfg + 0x108) == 0) return k;
    k.valid = true;
    k.max_players = R32(cfg + 0x4C);
    k.local_slot = std::min<uint32_t>(R32(cfg + 0x3D8), kMaxPlayers - 1);
    k.is_net = G<uint8_t>(cfg + 0x108);
    k.net_flag_109 = G<uint8_t>(cfg + 0x109);
    for (uint32_t i = 0; i < kMaxPlayers; ++i) {
        k.use_arcade[i] = G<uint8_t>(kUseArcade + i);
        k.sel_words[i] = G<int16_t>(kSelectedCar + i * 2);
        if (const uint32_t vptr = R32(cfg + 0x120 + i * kPlayerStride); city_parts::Filled(vptr)) {
            std::memcpy(k.vehicles[i].data(), HostPtr(vptr), kVehicleStride);
            k.has_vehicle[i] = true;
        }
    }
    return k;
}

void RestoreNetFields(uint32_t dst, const NetConfigKeep& k) {
    if (!dst || !k.valid) return;
    W32(dst + 0x4C, k.max_players);
    W32(dst + 0x3D8, k.local_slot);
    G<uint8_t>(dst + 0x108) = k.is_net;
    G<uint8_t>(dst + 0x109) = k.net_flag_109;
    for (uint32_t i = 0; i < kMaxPlayers; ++i) {
        G<uint8_t>(kUseArcade + i) = k.use_arcade[i];
        G<int16_t>(kSelectedCar + i * 2) = k.sel_words[i];
        if (k.has_vehicle[i]) {
            if (const uint32_t vptr = R32(dst + 0x120 + i * kPlayerStride); city_parts::Filled(vptr)) {
                std::memcpy(HostPtr(vptr), k.vehicles[i].data(), kVehicleStride);
            }
        }
    }
}

std::string LookupLocalizedAscii(X86Context& ctx, const char* key) {
    if (!key || !*key) return {};
    const size_t len = std::strlen(key);
    const uint32_t saved_esp = ctx.esp;
    ctx.esp -= uint32_t(len + 4) & ~3u;
    const uint32_t key_va = ctx.esp;
    std::memcpy(HostPtr(key_va), key, len + 1);
    const uint32_t rec = ThisCall(ctx, kFnLookupText, kTextTable, {key_va});
    ctx.esp = saved_esp;
    if (!rec) return {};
    const uint32_t wide_va = R32(rec + 8);
    if (!city_parts::Filled(wide_va)) return {};
    const auto* w = static_cast<const uint16_t*>(HostPtr(wide_va));
    std::string out;
    out.reserve(48);
    for (size_t i = 0; i < 64 && w[i]; ++i) {
        const uint16_t ch = w[i];
        if (ch >= 0x20 && ch < 0x7F)
            out.push_back(char(ch));
        else if (ch >= 0xA0 && ch <= 0xFF)
            out.push_back(char(ch));
    }
    return out;
}

std::string RaceDisplayName(X86Context& ctx, uint8_t city, int16_t race_idx, uint16_t event_id, bool is_tournament,
                            bool is_hookman) {
    const uint32_t db = R32(kCityDb);
    if (db && city < 4 && race_idx >= 0) {
        const uint32_t names_ptr = R32(db + uint32_t(city) * 0x50 + 0x18);
        if (city_parts::Filled(names_ptr)) {
            const uint32_t key_va = R32(names_ptr + uint32_t(race_idx) * 4);
            if (city_parts::Filled(key_va)) {
                const std::string raw = ReadCString(key_va, 64);
                if (!raw.empty()) {
                    char loc_key[96];
                    std::snprintf(loc_key, sizeof(loc_key), "RN_%s", raw.c_str());
                    std::string pretty = LookupLocalizedAscii(ctx, loc_key);
                    if (!pretty.empty()) return pretty;
                    return raw;
                }
            }
        }
    }
    char fallback[48];
    if (is_tournament)
        std::snprintf(fallback, sizeof(fallback), "Tournament #%u", unsigned(event_id));
    else if (is_hookman)
        std::snprintf(fallback, sizeof(fallback), "Rival Challenge #%u", unsigned(event_id));
    else
        std::snprintf(fallback, sizeof(fallback), "Career Event #%u", unsigned(event_id));
    return fallback;
}

// Periodically scan the local Career save (mcCareerData) and publish unlocked cities, active races, tournaments,
// and roaming Hookmen to the party so adaptive Co-op progression stays 100% accurate per save.
void ScanLocalCareerProgress(X86Context& ctx, bool force) {
    const uint64_t now = NowMs();
    if (!force && now - g_last_career_scan_ms < 1000) return;
    g_last_career_scan_ms = now;

    const uint32_t mgr = R32(kCareerMgr);
    const uint32_t career = mgr ? R32(mgr + 0x0C) : 0;
    if (!career) return;

    party::CareerProgress prog{};
    prog.valid = 1;
    prog.unlocked_cities_mask = 1u;  // San Diego is always unlocked.
    if (const uint32_t unlocks = R32(career + 0x0C); city_parts::Filled(unlocks)) {
        for (uint32_t c = 1; c < 4; ++c) {
            if (ThisCall(ctx, kFnIsCityUnlocked, unlocks, {c}) & 0xFF) {
                prog.unlocked_cities_mask |= uint8_t(1u << c);
            }
        }
    }
    g_local_unlocked_cities = prog.unlocked_cities_mask;

    const uint32_t done = ThisCall(ctx, kFnCareerTotalDone, career, {0xFFFFFFFFu});
    prog.completed_count = uint16_t(std::min<uint32_t>(done, 0xFFFFu));
    const int32_t cash = G<int32_t>(career + kCareerCashOffset);
    prog.cash = cash > 0 ? uint32_t(cash) : 0u;

    std::vector<net_activities::EventInfo> found;
    auto push_event = [&](uint8_t city, uint16_t eid, int16_t race_idx, bool is_tourn, bool is_hook, uint32_t prize) {
        if (!eid || city >= 4) return;
        for (const auto& existing : found) {
            if (existing.event_id == eid) return;
        }
        if (prog.active_count < party::kMaxSyncEvents) {
            prog.active_events[prog.active_count++] = eid;
        }
        found.push_back({
            .city = city,
            .event_id = eid,
            .race_idx = race_idx,
            .locally_eligible = true,
            .is_tournament = is_tourn,
            .is_hookman = is_hook,
            .cash = prize,
            .name = RaceDisplayName(ctx, city, race_idx, eid, is_tourn, is_hook),
        });
    };

    // Active Career races & Hookmen in [career + 0xA5C .. career + 0xA60] (stride 0x4C).
    const uint32_t r_begin = R32(career + 0xA5C);
    const uint32_t r_end = R32(career + 0xA60);
    if (city_parts::Filled(r_begin) && r_end > r_begin) {
        const uint32_t count = std::min<uint32_t>((r_end - r_begin) / 0x4C, 64u);
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t e = r_begin + i * 0x4C;
            const uint16_t eid = G<uint16_t>(e + 0x04);
            const int16_t ridx = G<int16_t>(e + 0x06);
            const int8_t city = G<int8_t>(e + 0x08);
            const uint8_t flags = G<uint8_t>(e + 0x24);
            const float fcash = G<float>(e + 0x28);
            const uint32_t prize = (std::isfinite(fcash) && fcash > 0.0f) ? uint32_t(fcash) : 0u;
            if (city >= 0 && city < 4) {
                push_event(uint8_t(city), eid, ridx, false, (flags & 1u) != 0, prize);
            }
        }
    }

    // Active Career tournaments in [career + 0xA6C .. career + 0xA70] (stride 0x50, state 2 at +0x4C).
    const uint32_t t_begin = R32(career + 0xA6C);
    const uint32_t t_end = R32(career + 0xA70);
    if (city_parts::Filled(t_begin) && t_end > t_begin) {
        const uint32_t count = std::min<uint32_t>((t_end - t_begin) / 0x50, 32u);
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t t = t_begin + i * 0x50;
            if (G<uint8_t>(t + 0x4C) != 2) continue;  // 2 = active/unlocked tournament
            const uint16_t eid = G<uint16_t>(t + 0x04);
            int16_t ridx = G<int16_t>(t + 0x06);
            const uint32_t round_idx = ThisCall(ctx, kFnTournCurRace, career, {i});
            if (round_idx != 0xFFFFFFFFu) {
                if (const uint32_t rentry = ThisCall(ctx, kFnGetRaceEvt, career, {round_idx});
                    city_parts::Filled(rentry)) {
                    ridx = G<int16_t>(rentry + 0x06);
                }
            }
            const int8_t city = G<int8_t>(t + 0x08);
            const float fcash = G<float>(t + 0x28);
            const uint32_t prize = (std::isfinite(fcash) && fcash > 0.0f) ? uint32_t(fcash) : 0u;
            if (city >= 0 && city < 4) {
                push_event(uint8_t(city), eid, ridx, true, false, prize);
            }
        }
    }

    // Replicate up to kMaxSyncEventDetails event summaries over MCP4 (prioritizing current city first)
    // so an advanced host/friend can directly view and launch a less-progressed teammate's unlocked events!
    const uint8_t cur_city = CurrentCity();
    auto append_detail = [&](const net_activities::EventInfo& ev) {
        if (prog.detail_count >= party::kMaxSyncEventDetails) return;
        for (uint16_t k = 0; k < prog.detail_count; ++k) {
            if (prog.event_details[k].event_id == ev.event_id) return;
        }
        auto& d = prog.event_details[prog.detail_count++];
        d.event_id = uint16_t(ev.event_id);
        d.race_idx = ev.race_idx;
        d.city = ev.city;
        d.flags = uint8_t((ev.is_tournament ? 1u : 0u) | (ev.is_hookman ? 2u : 0u));
        d.cash = ev.cash;
        const size_t nlen = std::min(ev.name.size(), d.name.size() - 1);
        std::memcpy(d.name.data(), ev.name.data(), nlen);
        d.name[nlen] = '\0';
    };
    for (const auto& ev : found) {
        if (ev.city == cur_city) append_detail(ev);
    }
    for (const auto& ev : found) {
        if (ev.city != cur_city) append_detail(ev);
    }

    {
        std::array<party::CareerEventSummary, party::kMaxSyncEvents> summaries{};
        const size_t n = std::min(found.size(), size_t(party::kMaxSyncEvents));
        for (size_t i = 0; i < n; ++i) {
            summaries[i].city = found[i].city;
            summaries[i].event_id = uint16_t(found[i].event_id);
            summaries[i].race_idx = found[i].race_idx;
            summaries[i].is_tournament = found[i].is_tournament;
            summaries[i].is_hookman = found[i].is_hookman;
            summaries[i].cash = found[i].cash;
            const size_t clen = std::min(found[i].name.size(), summaries[i].name.size() - 1);
            std::memcpy(summaries[i].name.data(), found[i].name.data(), clen);
            summaries[i].name[clen] = '\0';
        }
        party::SetLocalCareerEvents(summaries, n);
    }
    {
        std::lock_guard lock(g_events_lock);
        g_cached_events = std::move(found);
    }
    party::UpdateLocalCareerProgress(prog);
}

bool CityUnlockedLocally(X86Context& ctx, uint8_t city) {
    if (city == 0) return true;
    if (city >= 4) return false;
    if ((g_local_unlocked_cities & uint8_t(1u << city)) != 0) return true;
    // Query mcCareerData live so city-load hooks never fail before the 1 Hz scan runs.
    const uint32_t mgr = R32(kCareerMgr);
    const uint32_t career = mgr ? R32(mgr + 0x0C) : 0;
    const uint32_t unlocks = career ? R32(career + 0x0C) : 0;
    if (city_parts::Filled(unlocks) && (ThisCall(ctx, kFnIsCityUnlocked, unlocks, {uint32_t(city)}) & 0xFF)) {
        g_local_unlocked_cities |= uint8_t(1u << city);
        return true;
    }
    return false;
}

bool CityUnlockedLocallyCached(uint8_t city) {
    if (city == 0) return true;
    return city < 4 && (g_local_unlocked_cities & uint8_t(1u << city)) != 0;
}

bool EventInProgress(const party::CareerProgress& cp, uint16_t event_id) {
    const uint16_t n = std::min<uint16_t>(cp.active_count, uint16_t(party::kMaxSyncEvents));
    for (uint16_t i = 0; i < n; ++i) {
        if (cp.active_events[i] == event_id) return true;
    }
    return false;
}

// Adaptive mutual Co-op Career progression check:
// 1. Every connected party member must have synced their Career save (`cp.valid`) and unlocked `city`.
// 2. For a specific `event_id`: at least one connected member must currently have `event_id` active, AND every
//    other connected member must either ALSO have `event_id` active OR be strictly further progressed in Career
//    (`completed_count > min_owner_completed`) so an advanced player can ALWAYS start & help a friend's unlocked
//    races while nobody can ever drag a beginner into a locked late-game race.
bool CheckPartyCareerEligibility(const party::Room& room, uint8_t city, uint16_t event_id, unsigned& blocking_slot) {
    blocking_slot = party::kNoSlot;
    if (city >= 4) return false;

    // Count how many live human players exist in the System Link session so we NEVER allow a solo launch
    // while a remote player is connected in System Link but hasn't finished syncing their PC Party save yet.
    unsigned net_players = 0;
    if (IsNetworkGame()) {
        if (const uint32_t root = R32(kPlayerRoot)) {
            const uint32_t count = std::min<uint32_t>(R32(root + 0x28), kMaxPlayers);
            for (uint32_t i = 0; i < count; ++i) {
                if (city_parts::Filled(R32(root + 8 + i * 4))) ++net_players;
            }
        }
        if (const uint32_t cfg = R32(kGameConfig)) {
            const uint32_t cfg_max = std::min<uint32_t>(R32(cfg + 0x4C), kMaxPlayers);
            if (cfg_max > net_players) net_players = cfg_max;
        }
    }

    if (!party::Active()) {
        if (net_players >= 2) return false;
        return CityUnlockedLocallyCached(city);
    }

    unsigned synced_members = 0;
    bool any_owner = false;
    uint16_t min_owner_done = 0xFFFFu;
    for (unsigned i = 0; i < party::kCapacity; ++i) {
        if (room.members[i].presence == party::Presence::Empty) continue;
        const auto& cp = room.career[i];
        if (!cp.valid) {
            blocking_slot = i;
            return false;
        }
        ++synced_members;
        if ((cp.unlocked_cities_mask & uint8_t(1u << city)) == 0) {
            blocking_slot = i;
            return false;
        }
        if (event_id != 0 && EventInProgress(cp, event_id)) {
            any_owner = true;
            if (cp.completed_count < min_owner_done) min_owner_done = cp.completed_count;
        }
    }

    // If another player is present in the System Link room but hasn't joined/synced PC Party yet, block launch.
    if (net_players >= 2 && synced_members < 2) return false;

    if (event_id != 0) {
        if (!any_owner) return false;
        for (unsigned i = 0; i < party::kCapacity; ++i) {
            if (room.members[i].presence == party::Presence::Empty) continue;
            const auto& cp = room.career[i];
            if (EventInProgress(cp, event_id)) continue;
            if (cp.completed_count <= min_owner_done) {
                blocking_slot = i;
                return false;
            }
        }
    }
    return true;
}

int16_t LookupEventRaceIdx(const party::Room& room, uint16_t event_id) {
    {
        std::lock_guard lock(g_events_lock);
        for (const auto& e : g_cached_events) {
            if (e.event_id == event_id && e.race_idx >= 0) return e.race_idx;
        }
    }
    for (unsigned i = 0; i < party::kCapacity; ++i) {
        if (room.members[i].presence == party::Presence::Empty) continue;
        const auto& cp = room.career[i];
        const uint16_t n = std::min<uint16_t>(cp.detail_count, uint16_t(party::kMaxSyncEventDetails));
        for (uint16_t k = 0; k < n; ++k) {
            if (cp.event_details[k].event_id == event_id && cp.event_details[k].race_idx >= 0) {
                return cp.event_details[k].race_idx;
            }
        }
    }
    return -1;
}

// Launch a real MC3 Career race/tournament/Hookman event on the local client while preserving System Link.
// Supports BOTH native CareerMgr launch (when the event is active in the local save) AND seamless helper launch
// via GameConfig::SetupRace(city, race_idx) (when an advanced player joins/starts a less-progressed teammate's
// early-game race that the helper already completed & retired from their own active Career list).
bool ExecuteSyncedCareerLaunch(X86Context& ctx, uint8_t city, uint16_t event_id, int16_t race_idx_hint) {
    const uint32_t cfg = R32(kGameConfig);
    const uint32_t next = R32(kGameConfigNext);
    const uint32_t mgr = R32(kCareerMgr);
    const uint32_t career = mgr ? R32(mgr + 0x0C) : 0;
    const uint32_t stage_mgr = R32(kStageMgr);
    if (!cfg || !next || !mgr || !career || !stage_mgr || event_id == 0) return false;

    const NetConfigKeep keep = CaptureNetFields(cfg);
    g_in_synced_career_launch = true;

    // Resolve event_id safely against local mcCareerData (tournament or race) before calling PrepRace (0x277AE0),
    // which assumes a valid index in [career + 0xA5C .. 0xA60].
    uint16_t resolved_eid = 0;
    uint32_t r_idx = ThisCall(ctx, kFnFindTournEvt, career, {uint32_t(event_id)});
    if (r_idx != 0xFFFFFFFFu) {
        r_idx = ThisCall(ctx, kFnTournCurRace, career, {r_idx});
    } else {
        r_idx = ThisCall(ctx, kFnFindRaceEvt, career, {uint32_t(event_id)});
    }
    if (r_idx != 0xFFFFFFFFu) {
        if (const uint32_t entry = ThisCall(ctx, kFnGetRaceEvt, career, {r_idx}); city_parts::Filled(entry)) {
            resolved_eid = G<uint16_t>(entry + 0x04);
        }
    }

    const party::Room room = party::Snapshot();
    const int16_t eff_race_idx = race_idx_hint >= 0 ? race_idx_hint : LookupEventRaceIdx(room, event_id);

    if (resolved_eid != 0) {
        // Native Career race/tournament/Hookman setup (full CareerMgr progression & reward tracking).
        ThisCall(ctx, kFnCareerStartEvt, mgr, {uint32_t(resolved_eid)});
        ThisCall(ctx, kFnCareerPrepRace, mgr, {uint32_t(resolved_eid)});
        W32(mgr + 0x24, 4);  // active CareerMgr state = InRace
    } else if (eff_race_idx >= 0 && city < 4) {
        // Helper path: local player already beat & retired this early-game event, so configure the exact same
        // track, city, and AI opponents directly via GameConfig::SetupRace(city, race_idx) without crashing!
        ThisCall(ctx, kFnSetupRaceCfg, next, {uint32_t(city), uint32_t(eff_race_idx)});
        W32(next + 0x0C, 4u);  // default traffic
        W32(next + 0x10, 4u);  // default peds
        if (R32(next + 0x40) == 0) W32(next + 0x40, 3u);
        ThisCall(ctx, kFnSetAllAiVeh, next, {0});
        LOGI("net_activities: helper fallback setup via GameConfig::SetupRace(city=%u, race_idx=%d, event=%u)",
             unsigned(city), int(eff_race_idx), unsigned(event_id));
    } else {
        g_in_synced_career_launch = false;
        LOGW("net_activities: cannot launch event %u (not in local active list and race_idx unknown)",
             unsigned(event_id));
        return false;
    }

    // Restore System Link network fields onto kGameConfigNext so all human players stay connected!
    RestoreNetFields(next, keep);
    W32(kGameRules, 2);

    const uint32_t ai_opp = std::min<uint32_t>(R32(next + 0x40), 5u);
    net_menu::SetPendingCareerRace(event_id, city, uint8_t(ai_opp));

    // Host immediately broadcasts RaceSettings (including AI vehicle block) and arms the Start Barrier.
    if (room.state == party::State::Hosting) {
        party::RaceSettings rs = party::GetRaceSettings();
        rs.launch_seq += 1;
        rs.is_career = 1;
        rs.mode = uint8_t(R32(next + 0x18));
        rs.city = uint8_t(R32(next));
        rs.traffic = uint8_t(std::min<uint32_t>(R32(next + 0x0C), 4u));
        rs.peds = uint8_t(std::min<uint32_t>(R32(next + 0x10), 4u));
        rs.opponents = uint8_t(ai_opp);
        rs.career_event_id = event_id;
        std::memcpy(rs.ai_vehicle_block.data(), HostPtr(next + kAiVehBlockOff), party::kAiVehicleBlockSize);
        rs.has_ai_block = 1;
        party::SetRaceSettings(rs);
        party::BeginRaceBarrier(rs.launch_seq);
    }

    LOGI("net_activities: launching synced Co-op Career event %u (resolved=%u, city=%u, race_idx=%d, mode=%u, ai=%u)",
         unsigned(event_id), unsigned(resolved_eid), unsigned(city), int(eff_race_idx), R32(next + 0x18), ai_opp);

    // Reload directly into the Career race via StageMgr (8 = unload current city, 6 = load kGameConfigNext).
    const uint32_t vtbl = R32(stage_mgr);
    ThisCall(ctx, R32(vtbl + 4), stage_mgr, {kStageUnload});
    ThisCall(ctx, R32(vtbl + 4), stage_mgr, {kStageLoadCity});
    g_in_synced_career_launch = false;
    return true;
}

// Reload directly from a Co-op Career race back into shared Co-op Career Free Roam (mode = 1, rules = 2)
// while preserving the live System Link session (no Lobby roundtrip required!).
bool ExecuteReturnToCareerCruise(X86Context& ctx, uint8_t city) {
    const uint32_t cfg = R32(kGameConfig);
    const uint32_t next = R32(kGameConfigNext);
    const uint32_t stage_mgr = R32(kStageMgr);
    const uint32_t mgr = R32(kCareerMgr);
    if (!cfg || !next || !stage_mgr) return false;

    const uint8_t target_city = city < 4 ? city : (CurrentCity() < 4 ? CurrentCity() : 0u);
    const NetConfigKeep keep = CaptureNetFields(cfg);
    g_in_synced_career_launch = true;

    net_menu::ClearPendingCareerRace();
    W32(kGameRules, 2);

    // Use MC3's native CareerMgr::PrepCruise(city) (0x277350) so kGameConfigNext cleanly resets all race fields,
    // race_name, Hookman AI specs, weather, and traffic instead of leaving stale race pointers from PrepRace!
    if (mgr) {
        ThisCall(ctx, 0x277350, mgr, {uint32_t(target_city)});
        W32(mgr + 0x24, 3);  // CareerCruise
        W32(mgr + 0x2C, 3);  // CareerCruise
    } else {
        W32(next, target_city);
        W32(next + 0x18, 1u);
    }

    W32(next, target_city);
    W32(next + 0x0C, 4u);  // default traffic
    W32(next + 0x10, 4u);  // default peds
    W32(next + 0x18, 1u);  // CareerCruiseMode
    RestoreNetFields(next, keep);
    W32(kGameRules, 2);

    const party::Room room = party::Snapshot();
    if (room.state == party::State::Hosting) {
        party::RaceSettings rs = party::GetRaceSettings();
        rs.launch_seq += 1;
        rs.is_career = 1;
        rs.mode = 1;
        rs.city = target_city;
        rs.opponents = 0;
        rs.has_ai_block = 0;
        rs.career_event_id = 0;
        rs.race_name.fill('\0');
        party::SetRaceSettings(rs);
        party::ClearRaceBarrier();
    }

    g_last_return_flag = true;
    LOGI("net_activities: returning to Co-op Career Free Roam (city=%u)", unsigned(target_city));

    const uint32_t vtbl = R32(stage_mgr);
    ThisCall(ctx, R32(vtbl + 4), stage_mgr, {kStageUnload});
    ThisCall(ctx, R32(vtbl + 4), stage_mgr, {kStageLoadCity});
    g_in_synced_career_launch = false;
    return true;
}

// Unified gate for EVERY in-world Co-op Career trigger (street beacons, tournaments, clubs, and roaming Hookmen).
void HandleInWorldCareerTrigger(X86Context& ctx, uint16_t event_id) {
    const uint8_t city = CurrentCity();
    if (!event_id || city >= 4) return;

    const party::Room room = party::Snapshot();
    unsigned blocking_slot = party::kNoSlot;
    const bool pt = language::Translated();
    const uint64_t now = NowMs();
    if (!CheckPartyCareerEligibility(room, city, event_id, blocking_slot)) {
        if (now - g_last_beacon_propose_ms > 2500) {
            g_last_beacon_propose_ms = now;
            char msg[128];
            if (blocking_slot < party::kCapacity) {
                std::snprintf(msg, sizeof(msg),
                              pt ? "Player %u ainda nao desbloqueou esta corrida!\n"
                                   "Abra F10 -> Party para iniciar as corridas dele."
                                 : "Player %u has not unlocked this race yet!\n"
                                   "Open F10 -> Party to launch their unlocked races.",
                              blocking_slot + 1);
            } else {
                std::snprintf(msg, sizeof(msg), "%s",
                              pt ? "Corrida bloqueada no save de um jogador da party."
                                 : "Race is locked in a party member's save.");
            }
            party::PostNotice(pt ? "CORRIDA BLOQUEADA" : "RACE LOCKED", msg, false);
            LOGI("net_activities: blocked locked Career event %u (blocking_slot=%u)", unsigned(event_id),
                 blocking_slot);
        }
        return;
    }

    unsigned active_members = 0;
    for (auto p : room.players) {
        if (p != party::Presence::Empty) ++active_members;
    }

    int16_t race_idx = LookupEventRaceIdx(room, event_id);
    std::string label = RaceDisplayName(ctx, city, race_idx, event_id, false, false);
    {
        std::lock_guard lock(g_events_lock);
        for (const auto& e : g_cached_events) {
            if (e.event_id == event_id) {
                label = e.name;
                if (e.race_idx >= 0) race_idx = e.race_idx;
                break;
            }
        }
    }

    if (!party::Active() || active_members <= 1) {
        ExecuteSyncedCareerLaunch(ctx, city, event_id, race_idx);
        return;
    }

    if (!room.proposal.active && now - g_last_beacon_propose_ms > 2000) {
        g_last_beacon_propose_ms = now;
        party::ProposeActivity(party::ActivityKind::CareerRace, city, event_id, label, race_idx);
        LOGI("net_activities: proposed in-world Co-op Career event %u (%s, race_idx=%d)", unsigned(event_id),
             label.c_str(), int(race_idx));
    }
}

uint8_t PopCount8(uint8_t m) {
    uint8_t c = 0;
    while (m) {
        c += (m & 1u);
        m >>= 1;
    }
    return c;
}

// Two-phase synchronized race start barrier:
// Phase 1: Every peer freezes BOTH physics (kFixedStep = 0) and RaceState wall clock (0x1C3610) as soon as it
//          enters a multiplayer race, waits until the loading screen thread (0x1B9D0) completely exits and 3
//          in-city frames render, then immediately sends BarrierReady over TCP_NODELAY.
// Phase 2: Once ALL connected members are ready, the host broadcasts RTT-compensated BarrierGo so EVERY PC
//          unfreezes at the exact same instant -> plays the full Intro Cutscene -> 3-2-1 Countdown -> GO!
void UpdateStartBarrier(X86Context& ctx, uint32_t stage) {
    const uint32_t sm = R32(kStageMgr);
    const bool fade_done = sm && G<uint8_t>(sm + 8) == 0;

    // In open-world Cruise / Co-op Career (mode 0 or 1), there is no race countdown: if a guest finishes
    // loading after the host already moved to State 5 (Driving), it can miss the host's UDP state packet and
    // stay stuck in State 2/4 with HUD hidden and Large Map disabled. Wait until fade-in completes ([StageMgr+8]==0)
    // so 0x1C2845 calls PlayerMgr::ShowHud(1,1), then advance straight to State 5 and ensure local HUD is visible.
    if (IsNetworkGame() && IsOpenCityMode() && stage == kCityStage && !wide_picture::Loading() && fade_done) {
        if (const uint32_t rs = R32(kRaceState)) {
            const uint32_t cur_state = R32(rs + 4);
            if (cur_state >= 1 && cur_state < 5) {
                ThisCall(ctx, kFnRaceSetState, rs, {5});
                LOGI("net_activities: open-city transitioned RaceState %u -> 5 (Driving)", cur_state);
            }
            if (R32(rs + 4) == 5) {
                const uint32_t root = R32(kPlayerRoot);
                const uint32_t cfg = R32(kGameConfig);
                if (root && cfg) {
                    const uint32_t local = std::min<uint32_t>(R32(cfg + 0x3D8), kMaxPlayers - 1);
                    const uint32_t lp = R32(root + 8 + local * 4);
                    if (city_parts::Filled(lp) && R32(lp + 0x58) != 0 && G<uint8_t>(lp + 0x60) != 0) {
                        ThisCall(ctx, kFnShowAllHuds, root, {1, 1});
                        LOGI("net_activities: restored visible HUD for local player slot %u in open city", local);
                    }
                }
            }
        }
    }

    const bool in_net_race = IsNetworkGame() && !IsOpenCityMode() && stage == kCityStage;
    if (in_net_race && !g_was_in_race) {
        g_city_ready_frames = 0;
        g_barrier_sent_ready = false;
        g_wait_start_ms = NowMs();
        if (party::Active()) {
            const party::Room room = party::Snapshot();
            unsigned active_count = 0;
            for (auto p : room.players) {
                if (p != party::Presence::Empty) ++active_count;
            }
            g_barrier_holding = (active_count >= 2);
            if (g_barrier_holding) {
                const auto rs = party::GetRaceSettings();
                g_barrier_epoch = room.barrier.epoch ? room.barrier.epoch : (rs.launch_seq ? rs.launch_seq : 1u);
                if (room.state == party::State::Hosting) party::BeginRaceBarrier(g_barrier_epoch);
                g_waiting_for_players.store(true, std::memory_order_relaxed);
                LOGI("net_activities: start barrier ARMED (epoch=%u, members=%u)", g_barrier_epoch, active_count);
            }
        } else {
            g_barrier_holding = false;
        }
    } else if (!in_net_race) {
        if (g_barrier_holding || g_waiting_for_players.load(std::memory_order_relaxed)) {
            g_barrier_holding = false;
            g_waiting_for_players.store(false, std::memory_order_relaxed);
            party::SetWaitStatus({});
        }
        g_city_ready_frames = 0;
        g_barrier_sent_ready = false;
    }
    g_was_in_race = in_net_race;

    if (!g_barrier_holding || !party::Active()) {
        if (g_waiting_for_players.exchange(false, std::memory_order_relaxed)) party::SetWaitStatus({});
        return;
    }

    // Wait until the loading screen and fade-in transition are 100% gone AND the player car is spawned & rendered.
    const bool visually_loaded = !wide_picture::Loading() && fade_done && LocalCarPosVa() != 0;
    if (visually_loaded) {
        if (g_city_ready_frames < 10) ++g_city_ready_frames;
        if (g_city_ready_frames >= 3 && !g_barrier_sent_ready) {
            g_barrier_sent_ready = true;
            const party::Room room = party::Snapshot();
            if (room.barrier.epoch > g_barrier_epoch) g_barrier_epoch = room.barrier.epoch;
            party::ReportBarrierReady(g_barrier_epoch);
            LOGI("net_activities: local PC 100%% loaded -> sent BarrierReady (epoch=%u)", g_barrier_epoch);
        }
    }

    const party::Room room = party::Snapshot();
    const uint64_t now = NowMs();
    const uint64_t elapsed = now - g_wait_start_ms;

    uint8_t total = PopCount8(room.barrier.expected_mask);
    uint8_t ready = PopCount8(uint8_t(room.barrier.ready_mask & room.barrier.expected_mask));
    if (total == 0) {
        for (auto p : room.players) {
            if (p != party::Presence::Empty) ++total;
        }
        ready = g_barrier_sent_ready ? 1 : 0;
    }

    const bool host_said_go =
        room.barrier.released != 0 && (g_barrier_epoch == 0 || room.barrier.epoch >= g_barrier_epoch);
    const bool ready_to_unfreeze = (host_said_go && now >= room.barrier.go_at_local_ms) ||
                                   (total <= 1 && g_barrier_sent_ready) || (elapsed >= kMaxStartWaitMs);

    if (ready_to_unfreeze) {
        g_barrier_holding = false;
        g_waiting_for_players.store(false, std::memory_order_relaxed);
        party::SetWaitStatus({});

        // Reset RaceState wall clock and cleanly start from State 2 (Race Intro Cutscene) -> 3-2-1 Countdown -> GO!
        if (const uint32_t rs = R32(kRaceState)) {
            const uint32_t now_game_ms = CallGuest(ctx, kFnGetTimeMs, {});
            W32(rs + 0x40, now_game_ms);
            G<float>(rs + 0x10) = 0.0f;
            const uint32_t cur_state = R32(rs + 4);
            if (cur_state != 2) {
                ThisCall(ctx, kFnRaceSetState, rs, {2});
                W32(rs + 0x40, CallGuest(ctx, kFnGetTimeMs, {}));
                G<float>(rs + 0x08) = 0.0f;
            }
        }
        // Keep room.barrier.released latched until the next race/return-to-city/lobby clears it so guests
        // experiencing a slow frame never have BarrierGo wiped before their main thread reads it!
        LOGI("net_activities: start barrier RELEASED (epoch=%u, ready=%u/%u, waited=%llu ms) -> Intro Cutscene!",
             g_barrier_epoch, unsigned(ready), unsigned(total), static_cast<unsigned long long>(elapsed));
        return;
    }

    const uint8_t secs = uint8_t((kMaxStartWaitMs - std::min(elapsed, kMaxStartWaitMs) + 999) / 1000);
    party::SetWaitStatus(
        {.active = true, .ready = ready, .total = total, .seconds_left = secs, .launching = host_said_go});
}

}  // namespace

// Hook at 0x1CD7EC (on_true = 0x1CD7F5): allow Career street world (beacons, tournaments, Hookmen) in Co-op Career.
bool AllowMultiplayerCareerWorld(X86Context& ctx, uint8_t*) {
    if (!IsNetworkGame() || !IsOpenCityMode() || !party::GetOptions().shared_npcs) return false;
    const uint32_t obj = R32(ctx.esp + 0x24);
    if (!obj || !R32(kCareerMgr) || !CityUnlockedLocally(ctx, CurrentCity())) return false;
    LOGI("net_activities: enabling Career street markers, tournaments & Hookmen in Co-op Career");
    return true;
}

// Hook at 0x1CD816 (on_true = 0x1CD81F): attach local Career save and spawn markers/Hookmen in Co-op Career.
bool AllowMultiplayerCareerMarkers(X86Context& ctx, uint8_t*) {
    return IsNetworkGame() && IsOpenCityMode() && party::GetOptions().shared_npcs && R32(kCareerMgr) != 0 &&
           CityUnlockedLocally(ctx, CurrentCity());
}

// Hook at 0x1D19A9 (on_true = 0x1D19B2): keep [CareerCruiseMode + 0x1248]->vtable[0x28] active on Reset in
// Co-op Career so 3D street race beacons, club beacons, and tournament markers stay enabled on both host and guest.
bool AllowMultiplayerCareerBeacons(X86Context& ctx, uint8_t*) {
    if (!IsNetworkGame() || !net_menu::IsCareerSession() || !IsOpenCityMode()) return false;
    return ctx.esi != 0 && R32(ctx.esi + 0x1248) != 0;
}

// Hook at 0x1C2350 (on_true = 0x1C2366): do not skip the Race Intro Cutscene when entering State 3 in multiplayer.
bool KeepMultiplayerRaceIntro(X86Context&, uint8_t*) { return IsNetworkGame() && !IsOpenCityMode(); }

// Hook at 0x2C0D24 (on_true = 0x2C0D31): allow the Back button to open the Large Map (screen 49) in Co-op Career.
bool AllowMultiplayerCareerMap(X86Context&, uint8_t*) {
    return IsNetworkGame() && net_menu::IsCareerSession() && IsOpenCityMode();
}

// Hook at 0xD8980: retail multiplayer HUD POS X/Y only loops over human players (0xD8922..0xD8980).
// Add active AI opponent bots ([0x534074]+4) to the HUD racer total ([esi + 0x8C]) so POS shows e.g. 1/5.
void IncludeMultiplayerBotsInPos(X86Context& ctx, uint8_t*) {
    if (IsNetworkGame() && !IsOpenCityMode() && ctx.esi) {
        if (const uint32_t ai_mgr = R32(0x534074)) {
            const uint32_t ai_active = R32(ai_mgr + 4);
            if (ai_active > 0 && ai_active <= 8) {
                W32(ctx.esi + 0x8C, R32(ctx.esi + 0x8C) + ai_active);
            }
        }
    }
}

// OpenLargeMap (0x154550) and CloseLargeMap (0x1545C0), thiscall(), ret 0:
// Retail MC3 hardcodes GetPlayer(0) (`push 0; call 0x2BD910`) to read `[player + 0x58]` (HUD) and
// `[cfg + 0x120]` (slot 0 vehicle name) for the Large Map, while inner helpers like 0xCF630 call
// GetPlayer(local_slot). Temporarily alias slot 0 -> local_slot (leaving slot local_slot intact!) so both
// GetPlayer(0) and GetPlayer(local_slot) resolve to the guest's own HUD and vehicle.
namespace {
struct ScopedLocalPlayerZero {
    uint32_t root = 0;
    uint32_t cfg = 0;
    uint32_t saved_p0 = 0;
    uint32_t saved_v0 = 0;
    bool aliased_player = false;
    bool aliased_vehicle = false;
    ScopedLocalPlayerZero() {
        cfg = R32(kGameConfig);
        if (!cfg || G<uint8_t>(cfg + 0x108) == 0) return;
        const uint32_t slot = std::min<uint32_t>(R32(cfg + 0x3D8), kMaxPlayers - 1);
        if (slot == 0) return;
        root = R32(kPlayerRoot);
        if (root) {
            saved_p0 = R32(root + 8);
            const uint32_t pl = R32(root + 8 + slot * 4);
            if (city_parts::Filled(pl)) {
                W32(root + 8, pl);
                aliased_player = true;
            }
        }
        saved_v0 = R32(cfg + 0x120);
        const uint32_t vl = R32(cfg + 0x120 + slot * kPlayerStride);
        if (city_parts::Filled(vl)) {
            W32(cfg + 0x120, vl);
            aliased_vehicle = true;
        }
    }
    ~ScopedLocalPlayerZero() {
        if (aliased_player) W32(root + 8, saved_p0);
        if (aliased_vehicle) W32(cfg + 0x120, saved_v0);
    }
};
}  // namespace

X86_EXTERN_FUNC(__imp__sub_00154550);
X86_FUNC(sub_00154550) {
    ScopedLocalPlayerZero guard;
    __imp__sub_00154550(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_001545C0);
X86_FUNC(sub_001545C0) {
    ScopedLocalPlayerZero guard;
    __imp__sub_001545C0(ctx, base);
}

// MusicPlayer::Update (0x01D190, thiscall(), ret 0): at 0x1D2C8 when kGameRules == 2 (Career), retail calls
// GetPlayer(0) -> [eax + 0x58] without checking for NULL. When exiting the Garage back to San Diego in Co-op Career,
// kGameRules is already 2 while PlayerRoot still has 0 players during the loading screen, crashing at 0x1D2DA
// reading guest 0x00000058 (verified in crash dump ReClub 3.2026.12.29_02.57.53.dmp).
X86_EXTERN_FUNC(__imp__sub_0001D190);
X86_FUNC(sub_0001D190) {
    const uint32_t rules = R32(kGameRules);
    if (rules == 2) {
        const uint32_t root = R32(kPlayerRoot);
        const uint32_t count = root ? R32(root + 0x28) : 0;
        const uint32_t p0 = (root && count > 0) ? R32(root + 8) : 0;
        if (!p0) {
            W32(kGameRules, 1);
            __imp__sub_0001D190(ctx, base);
            W32(kGameRules, rules);
            return;
        }
    }
    ScopedLocalPlayerZero guard;
    __imp__sub_0001D190(ctx, base);
}

// MapUI::Update (0x0B2D80, thiscall(), ret 0): at 0xB2DB6 retail hardcodes GetPlayer(0) -> [car->input + 0x64] ->
// 0x2CAAD0. On a System Link guest (local_slot != 0), player[0] is the remote host whose +0x64 input object is NULL,
// crashing in 0x2CAAD0 reading [0x00000008] (verified in crash dump ReClub 3.2026.12.29_01.57.33.dmp).
X86_EXTERN_FUNC(__imp__sub_000B2D80);
X86_FUNC(sub_000B2D80) {
    ScopedLocalPlayerZero guard;
    __imp__sub_000B2D80(ctx, base);
}

// Controller/Input device update (0x2CAAD0, thiscall(), ret 0): defensive null-this guard so no guest/remote
// player slot can ever crash dereferencing [ecx + 8] if a caller passes a remote player's NULL input device.
X86_EXTERN_FUNC(__imp__sub_002CAAD0);
X86_FUNC(sub_002CAAD0) {
    if (!ctx.ecx) {
        Return(ctx, 0, 0);
        return;
    }
    __imp__sub_002CAAD0(ctx, base);
}

// CareerCruiseMode::Update (0x1D9330, thiscall(), ret 0): at 0x1D9350 retail hardcodes GetPlayer(0) to test
// proximity to street beacons, tournaments, and roaming Hookmen. Alias slot 0 -> local_slot so guests trigger
// beacons and Hookman challenges from their own car position rather than the host's.
X86_EXTERN_FUNC(__imp__sub_001D9330);
X86_FUNC(sub_001D9330) {
    ScopedLocalPlayerZero guard;
    __imp__sub_001D9330(ctx, base);
}

// CareerCruiseMode::Draw3DCallouts (0x1D7BF0, thiscall(int local_slot), ret 4): vtable slot +0x104 overrides
// CruiseMode's native multiplayer player nameplate renderer (0x1CB7D0) with Hookman callouts only.
// In multiplayer Co-op Career, draw BOTH Hookman callouts AND native MC3 3D player nameplates above every car!
X86_EXTERN_FUNC(__imp__sub_001D7BF0);
X86_FUNC(sub_001D7BF0) {
    const uint32_t self = ctx.ecx;
    const uint32_t local_slot = R32(ctx.esp + 4);
    __imp__sub_001D7BF0(ctx, base);
    if (IsNetworkGame() && self) {
        ThisCall(ctx, 0x1CB7D0, self, {local_slot});
    }
}

// SkipRaceIntro (0x1C2060, thiscall(), ret 0): retail MC3 skips the race intro cutscene whenever player_count > 1
// (0x1C2D1E -> 0x1C2D2A). Keep the full synchronized intro cutscene playing before the 3-2-1 countdown.
X86_EXTERN_FUNC(__imp__sub_001C2060);
X86_FUNC(sub_001C2060) {
    if (IsNetworkGame() && !IsOpenCityMode()) {
        Return(ctx, 0, 0);
        return;
    }
    __imp__sub_001C2060(ctx, base);
}

// RaceState::Update (0x1C3610, thiscall(), ret 0): in multiplayer, retail 0x1C3645 ignores kFixedStep and reads
// wall-clock time (0x20E150) directly. Freeze RaceState completely while WaitingForPlayers() is active so the
// intro cutscene and 3-2-1 countdown never tick before every player has finished loading!
X86_EXTERN_FUNC(__imp__sub_001C3610);
X86_FUNC(sub_001C3610) {
    if (g_waiting_for_players.load(std::memory_order_relaxed) && ctx.ecx) {
        W32(ctx.ecx + 0x40, CallGuest(ctx, kFnGetTimeMs, {}));
        G<float>(ctx.ecx + 0x10) = 0.0f;
        Return(ctx, 0, 0);
        return;
    }
    __imp__sub_001C3610(ctx, base);
}

// RaceState::RequestState (0x1C22D0, thiscall(int state), ret 4): ignore premature remote network transitions
// to State 4 (Countdown) or State 5 (Racing) while the synchronized Start Barrier is holding.
X86_EXTERN_FUNC(__imp__sub_001C22D0);
X86_FUNC(sub_001C22D0) {
    if (g_waiting_for_players.load(std::memory_order_relaxed)) {
        const uint32_t req = R32(ctx.esp + 4);
        if (req == 4 || req == 5) {
            Return(ctx, 0, 1);
            return;
        }
    }
    __imp__sub_001C22D0(ctx, base);
}

// CareerCruiseMode::StartEvent (0x1D8A10, thiscall(int slot_idx), ret 4): GPS / beacon slot starter.
X86_EXTERN_FUNC(__imp__sub_001D8A10);
X86_FUNC(sub_001D8A10) {
    if (!IsNetworkGame() || !net_menu::IsCareerSession() || g_in_synced_career_launch) {
        __imp__sub_001D8A10(ctx, base);
        return;
    }
    const uint32_t self = ctx.ecx;
    const uint32_t slot_idx = R32(ctx.esp + 4);
    const uint16_t event_id = self ? G<uint16_t>(self + slot_idx * 12 + 0x12E0) : 0;
    HandleInWorldCareerTrigger(ctx, event_id);
    Return(ctx, 0, 1);
}

// CareerCruiseMode::StartStreetRace (0x1D65C0, thiscall(uint16 event_id), ret 4): called at 0x1D94D0 when a player
// drives into a street race beacon or triggers an in-world race directly!
X86_EXTERN_FUNC(__imp__sub_001D65C0);
X86_FUNC(sub_001D65C0) {
    if (!IsNetworkGame() || !net_menu::IsCareerSession() || g_in_synced_career_launch) {
        __imp__sub_001D65C0(ctx, base);
        return;
    }
    const uint16_t event_id = uint16_t(R32(ctx.esp + 4) & 0xFFFFu);
    HandleInWorldCareerTrigger(ctx, event_id);
    Return(ctx, 0, 1);
}

// CareerCruiseMode::StartTournamentOrClub (0x1D6680, thiscall(uint16 event_id, uint8 flag), ret 8): called at
// 0x1D92DE when a player triggers a Tournament or Club beacon in-world!
X86_EXTERN_FUNC(__imp__sub_001D6680);
X86_FUNC(sub_001D6680) {
    if (!IsNetworkGame() || !net_menu::IsCareerSession() || g_in_synced_career_launch) {
        __imp__sub_001D6680(ctx, base);
        return;
    }
    const uint16_t event_id = uint16_t(R32(ctx.esp + 4) & 0xFFFFu);
    HandleInWorldCareerTrigger(ctx, event_id);
    Return(ctx, 0, 2);
}

// CareerCruiseMode::CheckHookmanTrigger (0x1D1550, thiscall(a0, a1, a2, a3), ret 0x10): called ONLY at 0x1D9124
// right before 0x1D917A launches a roaming Hookman rival challenge (with ebx pointing to the 0x4C event struct).
X86_EXTERN_FUNC(__imp__sub_001D1550);
X86_FUNC(sub_001D1550) {
    const uint32_t event_struct = ctx.ebx;
    __imp__sub_001D1550(ctx, base);
    if (IsNetworkGame() && net_menu::IsCareerSession() && !g_in_synced_career_launch && (ctx.eax & 0xFF) != 0) {
        const uint16_t event_id = city_parts::Filled(event_struct) ? G<uint16_t>(event_struct + 0x04) : 0;
        if (event_id != 0) HandleInWorldCareerTrigger(ctx, event_id);
        ctx.eax &= ~0xFFu;  // suppress solo retail fade/launch at 0x1D915C..0x1D9188
    }
}

// CareerMgr::StartEvent (0x277990, thiscall(uint16 event_id), ret 4): safety barrier guaranteeing NO
// un-synced Career race can arm [CareerMgr + 0x2C] = 4 and launch solo in Co-op Career multiplayer.
X86_EXTERN_FUNC(__imp__sub_00277990);
X86_FUNC(sub_00277990) {
    if (IsNetworkGame() && net_menu::IsCareerSession() && !g_in_synced_career_launch) {
        const uint16_t event_id = uint16_t(R32(ctx.esp + 4) & 0xFFFFu);
        LOGW("net_activities: intercepted un-synced CareerMgr::StartEvent(%u) -> routing through Co-op gate",
             unsigned(event_id));
        HandleInWorldCareerTrigger(ctx, event_id);
        Return(ctx, 0, 1);
        return;
    }
    __imp__sub_00277990(ctx, base);
}

// CareerMgr::PrepRace (0x277AE0, thiscall(uint16 event_id), ret 4): called directly by Large Map / Race Select
// (0x268760) and Series/Tournament menu (0x264C60) without calling StartEvent (0x277990)! Route through our Co-op
// eligibility gate so the Host can NEVER start a locked race solo via Map or Pause Menu.
X86_EXTERN_FUNC(__imp__sub_00277AE0);
X86_FUNC(sub_00277AE0) {
    if (IsNetworkGame() && net_menu::IsCareerSession() && !g_in_synced_career_launch) {
        const uint16_t event_id = uint16_t(R32(ctx.esp + 4) & 0xFFFFu);
        if (ctx.ecx) W32(ctx.ecx + 0x2C, 3);  // keep CareerMgr in CareerCruise so Transition won't launch solo
        LOGW("net_activities: intercepted un-synced CareerMgr::PrepRace(%u) -> routing through Co-op gate",
             unsigned(event_id));
        HandleInWorldCareerTrigger(ctx, event_id);
        Return(ctx, 0, 1);
        return;
    }
    __imp__sub_00277AE0(ctx, base);
}

// CareerMgr::Transition (0x2779D0, thiscall(uint8 skip_stage), ret 4): final hard gate ensuring NO single-player
// Career state transition (4=Race, 5=Cutscene, 2=CityChange) can ever reload ONE player solo in Co-op Career.
X86_EXTERN_FUNC(__imp__sub_002779D0);
X86_FUNC(sub_002779D0) {
    if (IsNetworkGame() && net_menu::IsCareerSession() && !g_in_synced_career_launch && ctx.ecx) {
        const uint8_t skip_stage = uint8_t(R32(ctx.esp + 4) & 0xFFu);
        const uint32_t next_state = R32(ctx.ecx + 0x2C);
        if (!skip_stage && (next_state == 4 || next_state == 5 || next_state == 2)) {
            LOGW("net_activities: blocked un-synced CareerMgr::Transition(next_state=%u) in Co-op Career", next_state);
            W32(ctx.ecx + 0x2C, 0);
            Return(ctx, 0, 1);
            return;
        }
    }
    __imp__sub_002779D0(ctx, base);
}

// CareerCruiseMode::StartHookmanFollow (0x1D8740, thiscall(int slot), ret 4) and StartHookmanFollow2 (0x1D88A0):
// Flashing headlights at a roaming Hookman triggers these directly in CareerCruiseMode::Update (0x1D952A/0x1D9683).
// Route through our Co-op eligibility gate so nobody can start a solo Hookman challenge that a peer hasn't unlocked.
X86_EXTERN_FUNC(__imp__sub_001D8740);
X86_FUNC(sub_001D8740) {
    if (IsNetworkGame() && net_menu::IsCareerSession() && !g_in_synced_career_launch) {
        const uint32_t self = ctx.ecx;
        const uint32_t slot_idx = R32(ctx.esp + 4);
        const uint16_t event_id = self ? G<uint16_t>(self + slot_idx * 12 + 0x12E0) : 0;
        if (event_id != 0) HandleInWorldCareerTrigger(ctx, event_id);
        Return(ctx, 0, 1);
        return;
    }
    __imp__sub_001D8740(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_001D88A0);
X86_FUNC(sub_001D88A0) {
    if (IsNetworkGame() && net_menu::IsCareerSession() && !g_in_synced_career_launch) {
        const uint32_t self = ctx.ecx;
        const uint32_t slot_idx = R32(ctx.esp + 4);
        const uint16_t event_id = self ? G<uint16_t>(self + slot_idx * 12 + 0x12E0) : 0;
        if (event_id != 0) HandleInWorldCareerTrigger(ctx, event_id);
        Return(ctx, 0, 1);
        return;
    }
    __imp__sub_001D88A0(ctx, base);
}

// MenuPostRace::ContinueToCruise (0x16B7F0, thiscall(), ret 0): route through synced ReturnToCareerCruise in Co-op.
X86_EXTERN_FUNC(__imp__sub_0016B7F0);
X86_FUNC(sub_0016B7F0) {
    if (IsNetworkGame() && net_menu::IsCareerSession()) {
        net_activities::RequestReturnToCareerCruise(ctx);
        Return(ctx, 0, 0);
        return;
    }
    __imp__sub_0016B7F0(ctx, base);
}

void AppendReturnToCareerCruiseRow(X86Context& ctx, const char* menu_name) {
    if (!IsNetworkGame() || !net_menu::IsCareerSession() || IsOpenCityMode()) return;
    const uint32_t nm = R32(kNetManager);
    const uint32_t local_id = nm ? R32(nm + 0x10) : 0xFFFFFFFFu;
    const uint32_t host_id = nm ? R32(nm + 0x18) : 0xFFFFFFFFu;
    if (!nm || local_id == 0xFFFFFFFFu || local_id != host_id) return;

    const uint32_t all = menus::All();
    const uint32_t list = all ? R32(all + kMenuListOff) : 0;
    if (!list) return;

    const uint32_t tab = R32(list + 0x258);
    const uint32_t next_row = (tab < 4) ? R32(list + tab * 4 + 0x238) : 0u;
    if (next_row == 0 || next_row >= 20) return;
    for (uint32_t r = 0; r < next_row; ++r) {
        if (R32(list + 0xEC + r * 0x10) == net_menu::kReturnCareerCruiseRow) return;
    }

    const uint32_t added =
        ThisCall(ctx, kAddRow, list, {next_row, 0, 0, net_menu::kReturnCareerCruiseRow, kStepMethod, 0, 2});
    const std::u16string label = language::Translated() ? u"Voltar a Carreira Livre" : u"Return to Career Cruise";
    const uint32_t saved_esp = ctx.esp;
    ctx.esp -= uint32_t((label.size() + 1) * sizeof(char16_t) + 3) & ~3u;
    std::copy_n(label.c_str(), label.size() + 1, static_cast<char16_t*>(HostPtr(ctx.esp)));
    ThisCall(ctx, kSetRowText, list, {added, 2, ctx.esp});
    ctx.esp = saved_esp;
    LOGI("net_activities: added %s 'Return to Career Cruise' button at row %u", menu_name, added);
}

// MenuPause::OnEnter (0x16BAD0, vtable entry — called via x86_icall): calls FillList (0x16ADD0) in the same
// translation unit, so hooking OnEnter guarantees our native "Voltar a Carreira Livre" row is appended in Pause!
X86_EXTERN_FUNC(__imp__sub_0016BAD0);
X86_FUNC(sub_0016BAD0) {
    __imp__sub_0016BAD0(ctx, base);
    AppendReturnToCareerCruiseRow(ctx, "Pause");
}

// MenuPostRace::OnEnter (0x16CA50, vtable entry) and MenuPostRace::FillList (0x16BFA0, cross-TU caller at 0x1549CC):
// append our native "Voltar a Carreira Livre" / "Return to Career Cruise" row in the Post-Race menu for the Host.
X86_EXTERN_FUNC(__imp__sub_0016CA50);
X86_FUNC(sub_0016CA50) {
    __imp__sub_0016CA50(ctx, base);
    AppendReturnToCareerCruiseRow(ctx, "Post-Race");
}

X86_EXTERN_FUNC(__imp__sub_0016BFA0);
X86_FUNC(sub_0016BFA0) {
    __imp__sub_0016BFA0(ctx, base);
    AppendReturnToCareerCruiseRow(ctx, "Post-Race");
}

// CareerDifficulty::ApplyOnCityLoad (0x1E42D0, thiscall(), ret 0): single-player Career rubber-band tuner
// (0x1E3F90) iterates [0x558838]+4 assuming 1 human player at slot 0 followed strictly by AI entries, crashing
// on empty multiplayer player slots ([0x00000014]) when maxPlayers > 1. Skip it in multiplayer sessions.
X86_EXTERN_FUNC(__imp__sub_001E42D0);
X86_FUNC(sub_001E42D0) {
    if (IsNetworkGame()) {
        Return(ctx, 0, 0);
        return;
    }
    __imp__sub_001E42D0(ctx, base);
}

// CareerMgr::PrepareNext (0x278270, thiscall(), ret 0): called when returning from a Career race to Career Cruise
// OR advancing to the next round of a Tournament. Preserve all System Link network fields in kGameConfigNext so
// Co-op Career stays connected across races and multi-race Tournaments!
X86_EXTERN_FUNC(__imp__sub_00278270);
X86_FUNC(sub_00278270) {
    const uint32_t cfg = R32(kGameConfig);
    const uint32_t next = R32(kGameConfigNext);
    const bool keep_net = IsNetworkGame() && net_menu::IsCareerSession();
    const NetConfigKeep keep = keep_net ? CaptureNetFields(cfg) : NetConfigKeep{};
    __imp__sub_00278270(ctx, base);
    if (keep.valid && next) {
        RestoreNetFields(next, keep);
        LOGI("net_activities: preserved System Link session across CareerMgr::PrepareNext (next mode=%u, city=%u)",
             R32(next + 0x18), R32(next));
    }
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
// Strictly separates Arcade System Link races (NO Career money or progression!) from Co-op Career races
// (Team Victory: any human player finishing 1st credits real native Career rewards to every eligible save!).
X86_EXTERN_FUNC(__imp__sub_001D1810);
X86_FUNC(sub_001D1810) {
    const uint32_t result = R32(ctx.esp + 4);
    const bool is_net = IsNetworkGame();
    const bool is_career_race = is_net && net_menu::IsCareerSession() && !IsOpenCityMode();

    // For Arcade multiplayer races (Circuit, Ordered, Unordered, CTF, etc.), guarantee kGameRules != 2
    // so the native handler NEVER credits Career cash or modifies Career saves.
    const uint32_t saved_rules = R32(kGameRules);
    if (is_net && !is_career_race && saved_rules == 2) W32(kGameRules, 1);

    const party::Room room = party::Snapshot();
    const bool won = (result == 0);
    if (is_career_race && won) {
        g_local_native_win_activity = room.activity.id;
    }

    __imp__sub_001D1810(ctx, base);

    if (is_net && !is_career_race && saved_rules == 2) W32(kGameRules, saved_rules);

    if (is_net && party::Active()) {
        LOGI("net_activities: %s race finished locally (result=%u, won=%s, activity=%u, event=%u)",
             is_career_race ? "Career" : "Arcade", result, won ? "yes" : "no", room.activity.id,
             unsigned(net_menu::ActiveCareerEventId()));
        if (is_career_race) {
            party::ReportActivityResult(room.activity.id, true, won, uint8_t(result + 1), true,
                                        net_menu::ActiveCareerEventId());
        }
    }
}

namespace net_activities {

std::vector<EventInfo> AvailableEvents(uint8_t city) {
    std::lock_guard lock(g_events_lock);
    std::vector<EventInfo> out;
    for (const auto& e : g_cached_events) {
        if (city != party::kNoCity && e.city != city) continue;
        out.push_back(e);
    }
    return out;
}

bool IsLocallyEligible(uint8_t city, uint32_t) { return CityUnlockedLocallyCached(city); }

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

void RequestReturnToCareerCruise(X86Context& ctx) {
    const uint8_t city = CurrentCity() < 4 ? CurrentCity() : 0u;
    if (party::Active()) {
        party::IssueCareerCommand(party::CareerCmdKind::ReturnToCity, city, 0, "Career Cruise", -1);
        LOGI("net_activities: requested synced ReturnToCareerCruise for party (city=%u)", unsigned(city));
    } else {
        ExecuteReturnToCareerCruise(ctx, city);
    }
}

void Tick(X86Context& ctx, uint32_t stage, uint32_t screen) {
    ScanLocalCareerProgress(ctx, false);
    UpdateStartBarrier(ctx, stage);
    if (!party::Active()) {
        g_last_activity_id = 0;
        g_last_lobby_seq = 0;
        g_lobby_seq_synced = false;
        g_career_cmd_synced = false;
        g_last_career_cmd_seq = 0;
        g_local_lobby_return_pending = false;
        g_local_lobby_return_ms = 0;
        g_last_return_flag = false;
        g_return = {};
        return;
    }

    const party::Room room = party::Snapshot();
    const auto& act = room.activity;

    // Synchronized "Return to Lobby": baseline lobby_seq on first active tick so late-joining guests never bounce.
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
                    ThisCall(ctx, 0x18C1B0, pause_mgr, {});
                    g_remote_lobby_return = false;
                    return;
                }
            }
        }
    }
    if (g_local_lobby_return_pending && (stage != kCityStage || NowMs() - g_local_lobby_return_ms >= 5000)) {
        g_local_lobby_return_pending = false;
    }

    // Synchronized Co-op Career commands (LaunchEvent / ChangeCity / ReturnToCity).
    if (!g_career_cmd_synced) {
        g_career_cmd_synced = true;
        g_last_career_cmd_seq = room.career_cmd.seq;
    } else if (room.career_cmd.seq != g_last_career_cmd_seq) {
        g_last_career_cmd_seq = room.career_cmd.seq;
        const auto& cmd = room.career_cmd;
        if (cmd.kind == party::CareerCmdKind::LaunchEvent && cmd.event_id != 0 && stage == kCityStage) {
            unsigned blocking = party::kNoSlot;
            if (CheckPartyCareerEligibility(room, cmd.city, cmd.event_id, blocking)) {
                ExecuteSyncedCareerLaunch(ctx, cmd.city, cmd.event_id, cmd.race_idx);
                return;
            }
        } else if (cmd.kind == party::CareerCmdKind::ReturnToCity && stage == kCityStage) {
            const bool pt = language::Translated();
            party::PostNotice(
                pt ? "VOLTANDO A CARREIRA LIVRE" : "RETURNING TO CAREER CRUISE",
                pt ? "Retornando com a party para o modo livre da cidade." : "Returning the party to Career Free Roam.",
                true);
            ExecuteReturnToCareerCruise(ctx, cmd.city);
            return;
        } else if (cmd.kind == party::CareerCmdKind::ChangeCity && cmd.city < 4 && cmd.city != CurrentCity() &&
                   stage == kCityStage) {
            if ((room.shared_cities_mask & uint8_t(1u << cmd.city)) != 0) {
                const uint32_t cfg = R32(kGameConfig);
                const uint32_t next = R32(kGameConfigNext);
                const uint32_t stage_mgr = R32(kStageMgr);
                if (cfg && next && stage_mgr) {
                    const NetConfigKeep keep = CaptureNetFields(cfg);
                    W32(next, cmd.city);
                    W32(next + 0x18, net_menu::IsCareerSession() ? 1u : 0u);
                    RestoreNetFields(next, keep);
                    LOGI("net_activities: synced city change -> city %u", unsigned(cmd.city));
                    const uint32_t vtbl = R32(stage_mgr);
                    ThisCall(ctx, R32(vtbl + 4), stage_mgr, {kStageUnload});
                    ThisCall(ctx, R32(vtbl + 4), stage_mgr, {kStageLoadCity});
                    return;
                }
            }
        }
    }

    // Track newly committed activities for local return-point restoration.
    if (act.id != 0 && act.id != g_last_activity_id) {
        g_last_activity_id = act.id;
        g_last_return_flag = false;
        std::array<float, 3> pos{};
        if (stage == kCityStage && ReadLocalCarPos(pos)) {
            g_return = {true, CurrentCity(), uint8_t(R32(kGameRules)), pos};
            LOGI("net_activities: saved return point for activity %u (city %u, %.1f, %.1f, %.1f)", act.id,
                 unsigned(g_return.city), pos[0], pos[1], pos[2]);
        }
    }

    // Shared Co-op Career Team Victory: STRICTLY gated on ActivityKind::CareerRace (NEVER fires for Arcade!).
    // Uses MC3's real native CareerMgr::ReportResult(0) (0x277EE0) so every eligible player earns the REAL cash
    // prize, REAL prize cars, REAL unlocks, and Tournament advancement in their own individual save.
    if (act.id != 0 && act.kind == party::ActivityKind::CareerRace && act.party_won && !HasAppliedReward(act.id)) {
        const bool pt = language::Translated();
        if (TryApplyRewardOnce(act.id, act.city, act.event_id)) {
            const uint32_t mgr = R32(kCareerMgr);
            const uint32_t career = mgr ? R32(mgr + 0x0C) : 0;
            int32_t earned = 0;
            if (mgr && career) {
                const int32_t before = G<int32_t>(career + kCareerCashOffset);
                // If another teammate won (so our local sub_001D1810 did not already pass 0 to CareerMgr),
                // invoke native CareerMgr::ReportResult(0) so this save receives real cash, car unlocks & progress!
                if (g_local_native_win_activity != act.id) {
                    const uint32_t saved_rules = R32(kGameRules);
                    W32(kGameRules, 2);
                    if (R32(mgr + 0x24) != 4 && act.event_id != 0) {
                        ThisCall(ctx, kFnCareerStartEvt, mgr, {act.event_id});
                        W32(mgr + 0x24, 4);
                    }
                    ThisCall(ctx, kFnCareerReportRes, mgr, {0});
                    W32(kGameRules, saved_rules);
                    G<uint8_t>(mgr + 0x20) = 1;  // mark local Career save dirty for autosave
                }
                const int32_t after = G<int32_t>(career + kCareerCashOffset);
                earned = std::max<int32_t>(0, after - before);
                ScanLocalCareerProgress(ctx, true);
                LOGI("net_activities: Co-op Career TEAM VICTORY by P%u (event=%u, delta=+$%d, balance=$%d)",
                     unsigned(act.winner_slot + 1), act.event_id, earned, after);
            }
            char detail[128];
            if (earned > 0) {
                std::snprintf(detail, sizeof(detail),
                              pt ? "Player %u venceu! +$%d e progresso aplicados ao seu save."
                                 : "Player %u won! +$%d and unlocks applied to your save.",
                              unsigned(act.winner_slot + 1), earned);
            } else {
                std::snprintf(detail, sizeof(detail),
                              pt ? "Player %u venceu! Progresso e recompensas aplicados ao seu save."
                                 : "Player %u won! Career progress and rewards applied to your save.",
                              unsigned(act.winner_slot + 1));
            }
            party::PostNotice(pt ? "VITORIA EM TIME!" : "TEAM VICTORY!", detail, true);
        } else {
            char detail[128];
            std::snprintf(detail, sizeof(detail),
                          pt ? "Player %u venceu! Cidade/evento bloqueado no seu save (sem premio)."
                             : "Player %u won! City/event locked in your save (prerequisites kept).",
                          unsigned(act.winner_slot + 1));
            party::PostNotice(pt ? "VITORIA EM TIME" : "TEAM VICTORY", detail, false);
        }
    }

    // Returning from an activity to the shared city: restore saved local position once back on road.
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
