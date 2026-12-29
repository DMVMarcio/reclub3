// Street garage access in multiplayer: opens the animated garage door on approach, transitions the local player
// into the garage when driving into the bay, yields party city authority before leaving, and restores the car
// outside the garage upon returning to the shared city.
#include "game/net_garage.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "app/app.h"
#include "common/language.h"
#include "common/party.h"
#include "core/log.h"
#include "game/city_parts.h"
#include "game/menus.h"
#include "game/net_menu.h"
#include "game/wide_picture.h"
#include "xdk/hle.h"

namespace xnet {
uint32_t RemotePeer();
}

using namespace kernel;
using menus::ThisCall;

namespace {

// Game configuration, stage manager, and player car position (see .claude/knowledge/game-internals.md).
constexpr uint32_t kGameConfig = 0x53F2E0;      // +0 city, +0x108 isNetworkGame
constexpr uint32_t kGameConfigNext = 0x53F2E4;  // next game config (copied to kGameConfig on ReloadCity)
constexpr uint32_t kGameRules = 0x53F2D4;
constexpr uint32_t kReturnModeByte = 0x50F128;  // 2 = Career, 3 = ReloadCity (0x16), else UnloadCity (6)
constexpr uint32_t kUseArcade = 0x53F2FC;       // byte[8]
constexpr uint32_t kSelectedCar = 0x53F2FE;     // int16[8]
constexpr uint32_t kCareerGarageCount = 0x53F80C;
constexpr uint32_t kStageMgr = 0x557ED0;
constexpr uint32_t kNetManager = 0x557EFC;  // +0x10 local id, +0x18 host id
constexpr uint32_t kPlayerRoot = 0x558814;  // [[p + 8] + 0x14] + 0x1C + 0x34 -> car Vec3
constexpr uint32_t kCityStage = 2;
constexpr uint32_t kCfgSize = 0x3E0;
constexpr uint32_t kVehicleStride = 0x108;
constexpr uint32_t kPlayerStride = 0x2C;
constexpr uint32_t kMaxPlayers = 8;

// Native garage door animation and garage entry helpers (verified in 0x364D7C, 0x18C60F, 0x144180).
constexpr uint32_t kAnimPropPlay = 0x19C550;    // thiscall(state=4, reset=0) on anim_garagedoor prop
constexpr uint32_t kSaveReturnMode = 0x144180;  // cdecl(rules)
constexpr uint32_t kStageGarageReq = 0x12;      // [0x557ED0]->vtable[+4](0x12) enters Garage stage

// Prop vtables with world position at +0x48 vs +0x14 (verified by out/network_world.py).
constexpr uint32_t kPropVtableMatrixA = 0x4640B8;
constexpr uint32_t kPropVtableMatrixB = 0x464E48;
constexpr uint32_t kGarageEntryVtable = 0x46B8A0;

net_garage::ReturnPoint g_return{};
bool g_was_in_garage = false;
bool g_returning_from_garage = false;
uint32_t g_opened_door = 0;
uint32_t g_approach_door = 0;
std::array<float, 3> g_approach_pos{};
std::array<float, 3> g_prev_car_pos{};
bool g_has_prev_pos = false;
uint32_t g_restore_cooldown = 0;
uint32_t g_auto_party_peer = 0;
bool g_auto_party_hosted = false;
std::array<uint32_t, party::kCapacity> g_seen_vehicle_seq{};
bool g_vehicle_seq_synced = false;

struct GarageBay {
    uint32_t door_prop = 0;
    uint32_t trig_va = 0;
    uint32_t city = 0;
    std::array<float, 3> a{};
    std::array<float, 3> b{};
};
std::vector<GarageBay> g_garage_bays;

// Snapshot of the active multiplayer session taken before 0x268F10 wipes kGameConfigNext/kGameConfig on garage entry.
struct SavedMpSession {
    bool valid = false;
    bool restore_rules = false;
    uint32_t rules = 1;
    uint32_t local_slot = 0;
    std::array<uint8_t, kCfgSize> cfg{};
    std::array<std::array<uint8_t, kVehicleStride>, kMaxPlayers> vehicles{};
    std::array<bool, kMaxPlayers> has_vehicle{};
    std::array<uint8_t, kMaxPlayers> use_arcade{};
    std::array<int16_t, kMaxPlayers> sel_words{};
};
SavedMpSession g_mp_saved{};

void SaveMpSession() {
    const uint32_t cfg = R32(kGameConfig);
    if (!cfg || G<uint8_t>(cfg + 0x108) == 0) return;
    g_mp_saved = {};
    g_mp_saved.valid = true;
    const uint32_t cur_rules = R32(kGameRules);
    const uint32_t ret_rules = G<uint8_t>(kReturnModeByte);
    g_mp_saved.rules = (cur_rules != 5 && cur_rules != 3 && cur_rules != 0)   ? cur_rules
                       : (ret_rules != 5 && ret_rules != 3 && ret_rules != 0) ? ret_rules
                                                                              : 1u;
    g_mp_saved.local_slot = std::min<uint32_t>(R32(cfg + 0x3D8), kMaxPlayers - 1);
    std::memcpy(g_mp_saved.cfg.data(), HostPtr(cfg), kCfgSize);
    for (uint32_t i = 0; i < kMaxPlayers; ++i) {
        g_mp_saved.use_arcade[i] = G<uint8_t>(kUseArcade + i);
        g_mp_saved.sel_words[i] = G<int16_t>(kSelectedCar + i * 2);
        if (const uint32_t vptr = R32(cfg + 0x120 + i * kPlayerStride)) {
            std::memcpy(g_mp_saved.vehicles[i].data(), HostPtr(vptr), kVehicleStride);
            g_mp_saved.has_vehicle[i] = true;
        }
    }
    LOGI("net_garage: saved multiplayer session before garage (rules=%u, maxP=%u, local_slot=%u)", g_mp_saved.rules,
         R32(cfg + 0x4C), g_mp_saved.local_slot);
}

void RestoreMpSessionToNext(const uint8_t* chosen_veh, bool has_chosen, uint8_t chosen_career_sel) {
    const uint32_t next = R32(kGameConfigNext);
    if (!next || !g_mp_saved.valid) return;

    // Preserve the live guest heap pointers at +0x120 + i * 0x2C while restoring all scalar/metadata fields.
    std::array<uint32_t, kMaxPlayers> live_ptrs{};
    for (uint32_t i = 0; i < kMaxPlayers; ++i) live_ptrs[i] = R32(next + 0x120 + i * kPlayerStride);
    std::memcpy(HostPtr(next), g_mp_saved.cfg.data(), kCfgSize);
    for (uint32_t i = 0; i < kMaxPlayers; ++i) {
        W32(next + 0x120 + i * kPlayerStride, live_ptrs[i]);
        if (live_ptrs[i] && g_mp_saved.has_vehicle[i]) {
            std::memcpy(HostPtr(live_ptrs[i]), g_mp_saved.vehicles[i].data(), kVehicleStride);
        }
        G<uint8_t>(kUseArcade + i) = g_mp_saved.use_arcade[i];
        G<int16_t>(kSelectedCar + i * 2) = g_mp_saved.sel_words[i];
    }

    const uint32_t local = g_mp_saved.local_slot;
    if (has_chosen && live_ptrs[local]) {
        std::memcpy(HostPtr(live_ptrs[local]), chosen_veh, kVehicleStride);
        if (G<uint8_t>(kCareerGarageCount) > 0 && G<uint8_t>(0x50F130) == 0) {
            G<uint8_t>(kUseArcade + local) = 0;
            G<int16_t>(kSelectedCar + local * 2) = int16_t(chosen_career_sel);
        }
    }
    // Use return mode 1 (stage request 6 -> return straight to City stage 2). Mode 3 triggers request 0x16 (FrontEnd).
    G<uint8_t>(kReturnModeByte) = uint8_t(g_mp_saved.rules);
    g_mp_saved.restore_rules = true;
    LOGI("net_garage: restored multiplayer session for city return (rules=%u, local_slot=%u)", g_mp_saved.rules, local);
}

bool IsNetworkGame() {
    const uint32_t cfg = R32(kGameConfig);
    return cfg && G<uint8_t>(cfg + 0x108) != 0;
}

bool IsOpenCityMode() {
    const uint32_t cfg = R32(kGameConfig);
    if (!cfg) return false;
    const uint32_t mode = R32(cfg + 0x18);
    return mode == 0 || mode == 1;  // 0 = Cruise, 1 = CareerCruise (never allow garage entry during a race)
}

uint8_t CurrentCity() {
    const uint32_t cfg = R32(kGameConfig);
    return cfg ? uint8_t(R32(cfg)) : party::kNoCity;
}

uint32_t LocalPlayerVa() {
    const uint32_t root = R32(kPlayerRoot);
    if (!root) return 0;
    const uint32_t cfg = R32(kGameConfig);
    const uint32_t local = (cfg && G<uint8_t>(cfg + 0x108)) ? std::min<uint32_t>(R32(cfg + 0x3D8), 7u) : 0u;
    uint32_t p = R32(root + 8 + local * 4);
    if (!city_parts::Filled(p)) p = R32(root + 8);
    return city_parts::Filled(p) ? p : 0;
}

uint32_t LocalCarPosVa() {
    uint32_t p = LocalPlayerVa();
    if (!p) return 0;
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

bool NearestGarageDoor(const std::array<float, 3>& car_pos, uint32_t& door_prop, std::array<float, 3>& door_pos,
                       float& dist_out) {
    constexpr float kMaxDistSq = 40.0f * 40.0f;
    bool found = false;
    float best = kMaxDistSq;
    city_parts::ForEachProp([&](uint32_t prop) {
        const uint32_t kind = R32(prop + 0x10);
        const uint32_t name_va = kind ? R32(kind + 0xC) : 0;
        if (!city_parts::Filled(name_va)) return;
        const char* name = static_cast<const char*>(HostPtr(name_va));
        if (!name || !std::strstr(name, "anim_garagedoor")) return;
        const uint32_t vt = R32(prop);
        const uint32_t at = (vt == kPropVtableMatrixA || vt == kPropVtableMatrixB) ? 0x48u : 0x14u;
        const float px = G<float>(prop + at);
        const float py = G<float>(prop + at + 4);
        const float pz = G<float>(prop + at + 8);
        const float dx = px - car_pos[0], dy = py - car_pos[1], dz = pz - car_pos[2];
        const float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < best) {
            best = d2;
            door_prop = prop;
            door_pos = {px, py, pz};
            found = true;
        }
    });
    if (found) dist_out = std::sqrt(best);
    return found;
}

void SaveReturnOutside(const std::array<float, 3>& car_pos, const std::array<float, 3>& door_pos) {
    float dx = car_pos[0] - door_pos[0];
    float dz = car_pos[2] - door_pos[2];
    const float len = std::sqrt(dx * dx + dz * dz);
    if (len > 0.5f) {
        dx = dx / len * 15.0f;
        dz = dz / len * 15.0f;
    } else {
        dx = 0.0f;
        dz = 15.0f;
    }
    g_return = {true, CurrentCity(), {door_pos[0] + dx, car_pos[1] + 0.25f, door_pos[2] + dz}};
}

float Cross2D(float ax, float az, float bx, float bz) { return ax * bz - az * bx; }

bool SegmentsIntersect2D(float p0x, float p0z, float p1x, float p1z, float a0x, float a0z, float a1x, float a1z) {
    const float r_x = p1x - p0x, r_z = p1z - p0z;
    const float s_x = a1x - a0x, s_z = a1z - a0z;
    const float denom = Cross2D(r_x, r_z, s_x, s_z);
    if (std::fabs(denom) < 1e-5f) return false;
    const float qp_x = a0x - p0x, qp_z = a0z - p0z;
    const float t = Cross2D(qp_x, qp_z, s_x, s_z) / denom;
    const float u = Cross2D(qp_x, qp_z, r_x, r_z) / denom;
    return t >= 0.0f && t <= 1.0f && u >= -0.15f && u <= 1.15f;
}

bool DoorwayLineForProp(X86Context& ctx, uint32_t door_prop, const std::array<float, 3>& door_pos,
                        std::array<float, 3>& a_out, std::array<float, 3>& b_out) {
    for (const auto& bay : g_garage_bays) {
        if (bay.door_prop == door_prop) {
            a_out = bay.a;
            b_out = bay.b;
            return true;
        }
    }
    if (!city_parts::Filled(door_prop)) return false;
    const uint32_t vt = R32(door_prop);
    const uint32_t get_mtx = city_parts::Filled(vt) ? R32(vt + 0x1C) : 0;
    if (!get_mtx) return false;
    const uint32_t mtx = ThisCall(ctx, get_mtx, door_prop, {});
    if (!city_parts::Filled(mtx)) return false;
    float rx = G<float>(mtx);
    float ry = G<float>(mtx + 4);
    float rz = G<float>(mtx + 8);
    const float rlen = std::sqrt(rx * rx + rz * rz);
    if (rlen < 1e-3f) return false;
    rx /= rlen;
    rz /= rlen;
    constexpr float kHalfWidth = 3.8f;
    a_out = {door_pos[0] - rx * kHalfWidth, door_pos[1] - ry * kHalfWidth, door_pos[2] - rz * kHalfWidth};
    b_out = {door_pos[0] + rx * kHalfWidth, door_pos[1] + ry * kHalfWidth, door_pos[2] + rz * kHalfWidth};
    return true;
}

void EnterGarageFromBay(X86Context& ctx, uint32_t door_prop, const std::array<float, 3>& door_pos,
                        const std::array<float, 3>& car_pos, const char* reason) {
    const std::array<float, 3>& outside_ref = (g_approach_door == door_prop) ? g_approach_pos : car_pos;
    SaveReturnOutside(outside_ref, door_pos);
    g_approach_door = 0;
    g_restore_cooldown = 180;
    party::NotifyEnteringGarage();
    LOGI("net_garage: local player entering garage via %s (city %u)", reason, unsigned(g_return.city));
    const uint32_t saved_rules = R32(kGameRules);
    W32(kGameRules, 1);
    if (const uint32_t all = menus::All()) {
        if (const uint32_t pause_mgr = R32(all + 0x58)) {
            ThisCall(ctx, 0x18C5C0, pause_mgr, {});
        } else if (const uint32_t stage_mgr = R32(kStageMgr)) {
            ThisCall(ctx, R32(R32(stage_mgr) + 4), stage_mgr, {kStageGarageReq});
        }
    } else if (const uint32_t stage_mgr = R32(kStageMgr)) {
        ThisCall(ctx, R32(R32(stage_mgr) + 4), stage_mgr, {kStageGarageReq});
    }
    CallGuest(ctx, kSaveReturnMode, {1});
    W32(kGameRules, saved_rules);
}

}  // namespace

// Hook at 0x1CD838 (on_true = 0x1CD860): bypass the single-player gate so garage door openers (0x1E3140) and
// interior bay entry triggers (0x1E2DA0) are created in multiplayer Cruise AND Co-op Career (where LoadRace
// temporarily clears cfg+0x108 to 0 while constructing CareerCruiseMode).
bool AllowMultiplayerGarageDoors(X86Context&, uint8_t*) {
    if ((!IsNetworkGame() && !net_menu::IsLoadingNetworkSession()) || !IsOpenCityMode() ||
        !party::GetOptions().street_garage) {
        return false;
    }
    LOGI("net_garage: enabling street garage doors and triggers in multiplayer %s",
         net_menu::IsCareerSession() ? "Co-op Career" : "Cruise");
    return true;
}

// Career::IsCityUnlocked (0x289CE0, thiscall(uint32_t city_id), ret 4):
// During multiplayer open-city load (0x1CDA74), always treat the active city as unlocked so street garage
// triggers are instantiated in San Diego, Atlanta, Detroit, and Tokyo even on brand-new guest saves.
X86_EXTERN_FUNC(__imp__sub_00289CE0);
X86_FUNC(sub_00289CE0) {
    if ((IsNetworkGame() || net_menu::IsLoadingNetworkSession()) && IsOpenCityMode() &&
        party::GetOptions().street_garage) {
        if (R32(ctx.esp + 4) == CurrentCity()) {
            Return(ctx, 1, 1);
            return;
        }
    }
    __imp__sub_00289CE0(ctx, base);
}

// GarageEntry constructor (0x1E2DA0, thiscall(prop, city), ret 8):
// Record every instantiated street garage doorway line segment and ensure bidirectional crossing is enabled.
X86_EXTERN_FUNC(__imp__sub_001E2DA0);
X86_FUNC(sub_001E2DA0) {
    const uint32_t prop = R32(ctx.esp + 4);
    const uint32_t city = R32(ctx.esp + 8);
    __imp__sub_001E2DA0(ctx, base);
    const uint32_t trig = ctx.eax;
    if (trig && (IsNetworkGame() || net_menu::IsLoadingNetworkSession())) {
        G<uint8_t>(trig + 0x50) = 0;  // 0 = bidirectional in sub_0008FEC0 (sub_001E2DA0 leaves +0x50 uninitialized)
        GarageBay bay{};
        bay.door_prop = prop;
        bay.trig_va = trig;
        bay.city = city;
        bay.a = {G<float>(trig + 0x38), G<float>(trig + 0x3C), G<float>(trig + 0x40)};
        bay.b = {G<float>(trig + 0x44), G<float>(trig + 0x48), G<float>(trig + 0x4C)};
        g_garage_bays.push_back(bay);
        LOGI("net_garage: registered GarageEntry trigger 0x%08X (prop=0x%08X, city=%u, A=(%.1f,%.1f) B=(%.1f,%.1f))",
             trig, prop, city, bay.a[0], bay.a[2], bay.b[0], bay.b[2]);
    }
}

// Line-crossing trigger test (0x364FB0, thiscall(player), ret 4; vtable 0x46B8A0 +0x10 for GarageEntry):
// In multiplayer, only test the LOCAL player's car against GarageEntry triggers so remote peers driving into
// the bay never trip or permanently consume ([trigger+0x0C] = 2) the local player's garage entry trigger.
X86_EXTERN_FUNC(__imp__sub_00364FB0);
X86_FUNC(sub_00364FB0) {
    if (ctx.ecx && R32(ctx.ecx) == kGarageEntryVtable && IsNetworkGame()) {
        if (!IsOpenCityMode() || !party::GetOptions().street_garage || g_restore_cooldown > 0) {
            Return(ctx, 0, 1);
            return;
        }
        const uint32_t tested_player = R32(ctx.esp + 4);
        const uint32_t local_player = LocalPlayerVa();
        if (!local_player || tested_player != local_player) {
            Return(ctx, 0, 1);
            return;
        }
    }
    __imp__sub_00364FB0(ctx, base);
}

// Garage door proximity check, thiscall(player), ret 4 (vtable 0x46B928 +0x10).
// In multiplayer, only test the LOCAL player's car so a remote player entering a garage bay never pulls us in.
X86_EXTERN_FUNC(__imp__sub_001E2D60);
X86_EXTERN_FUNC(sub_00364C30);
X86_FUNC(sub_001E2D60) {
    if (!IsNetworkGame() || !IsOpenCityMode() || !party::GetOptions().street_garage) {
        __imp__sub_001E2D60(ctx, base);
        return;
    }
    const uint32_t tested_player = R32(ctx.esp + 4);
    const uint32_t local_player = LocalPlayerVa();
    if (!local_player || tested_player != local_player) {
        Return(ctx, 0, 1);
        return;
    }
    sub_00364C30(ctx, base);
}

// Replay manager destroy, cdecl(), ret 0.
// In System Link Cruise the replay manager pointer at 0x4CBAE0 can hold a stale address when leaving the city for
// the garage; validate its vtable lies in .rdata before invoking the virtual destructor.
X86_EXTERN_FUNC(__imp__sub_00023C60);
X86_FUNC(sub_00023C60) {
    constexpr uint32_t kReplayMgr = 0x4CBAE0;
    constexpr uint32_t kRdataStart = 0x447000, kRdataEnd = 0x4B6000;
    if (const uint32_t mgr = R32(kReplayMgr)) {
        const uint32_t vt = R32(mgr);
        if (vt < kRdataStart || vt >= kRdataEnd) {
            W32(kReplayMgr, 0);
            Return(ctx, 0, 0);
            return;
        }
    }
    __imp__sub_00023C60(ctx, base);
}

// Replay manager per-frame record update, thiscall(), ret 0.
// Instant Replay is unavailable in multiplayer; skipping recording prevents the replay ring-buffer from overflowing
// the 64 MB Xbox contiguous memory pool (0x20E4BA -> read 0x84000000) when 3+ custom cars and NPCs are loaded.
X86_EXTERN_FUNC(__imp__sub_00023D00);
X86_FUNC(sub_00023D00) {
    if (IsNetworkGame()) {
        Return(ctx, 0, 0);
        return;
    }
    __imp__sub_00023D00(ctx, base);
}

// Garage entry config reset, cdecl(), ret 0 (called from 0x21B0E and 0x21B61 when entering the Garage stage).
// Retail MC3 wipes kGameConfigNext/kGameConfig to single-player here (isNetworkGame=0, maxPlayers=1, AI=1), which
// kicked multiplayer players into a solo save upon exiting the garage. Snapshot the live session first.
X86_EXTERN_FUNC(__imp__sub_00268F10);
X86_FUNC(sub_00268F10) {
    SaveMpSession();
    __imp__sub_00268F10(ctx, base);
}

// Garage exit (0x142E20) and quick exit (0x143160), thiscall(), ret 0.
// Force ReloadCity (0x50F128 = 3), restore the saved multiplayer kGameConfigNext after the native exit copies the
// chosen car into slot 0, and place the chosen car into local_slot instead of overwriting slot 0 for guests.
static void HandleGarageExit(X86Context& ctx, uint8_t* base, void (*imp)(X86Context&, uint8_t*)) {
    if (!g_mp_saved.valid) {
        imp(ctx, base);
        return;
    }
    std::array<uint8_t, kVehicleStride> chosen{};
    bool has_chosen = false;
    uint8_t chosen_career_sel = 0;
    if (ctx.ecx) {
        const uint32_t idx = R32(ctx.ecx + 0x72C);
        chosen_career_sel = G<uint8_t>(ctx.ecx + 0x731);
        if (idx < 2) {
            if (const uint32_t car_ptr = R32(ctx.ecx + idx * 4 + 0x71C); city_parts::Filled(car_ptr)) {
                std::memcpy(chosen.data(), HostPtr(car_ptr), kVehicleStride);
                has_chosen = true;
            }
        }
    }
    // Force return mode 1 during __imp__ so Exit Garage always requests Stage 6 (City) directly instead of FrontEnd;
    // RestoreMpSessionToNext then restores g_mp_saved.rules (1 for Arcade Cruise, 2 for Co-op Career).
    g_returning_from_garage = true;
    G<uint8_t>(kReturnModeByte) = 1;
    imp(ctx, base);
    RestoreMpSessionToNext(chosen.data(), has_chosen, chosen_career_sel);

    // If this player just purchased their first Career car (or upgraded/swapped cars) in Co-op Career,
    // run native Career progression triggers immediately so San Diego races & Hookmen unlock on city return.
    if (g_mp_saved.rules == 2 && G<uint8_t>(kCareerGarageCount) > 0) {
        const uint32_t next = R32(kGameConfigNext);
        const uint32_t city = next ? R32(next) : 0u;
        net_menu::RefreshCareerProgression(ctx, city);
    }

    // Broadcast the player's updated 0x108-byte vehicle configuration to all party peers so remote screens
    // immediately load the newly bought, swapped, or customized vehicle instead of keeping the old car!
    if (has_chosen && party::Active()) {
        const uint32_t local = g_mp_saved.local_slot;
        const uint8_t use_arc = G<uint8_t>(kUseArcade + local);
        const int16_t sel = G<int16_t>(kSelectedCar + local * 2);
        party::PublishLocalVehicle(uint8_t(local), use_arc, sel, chosen.data());
        LOGI("net_garage: broadcast updated vehicle config for game_slot=%u (arcade=%u, sel=%d)", local,
             unsigned(use_arc), int(sel));
    }
}

X86_EXTERN_FUNC(__imp__sub_00142E20);
X86_FUNC(sub_00142E20) { HandleGarageExit(ctx, base, __imp__sub_00142E20); }

X86_EXTERN_FUNC(__imp__sub_00143160);
X86_FUNC(sub_00143160) { HandleGarageExit(ctx, base, __imp__sub_00143160); }

// netManager::SyncStateBarrier (0x1AD9D0, thiscall(uint32_t target_state, uint32_t wait_flag), ret 8):
// Called at 0x211F6 (state 5) and 0x21265 (state 7) when reloading the city. When ONE player returns locally
// from the Street Garage while the rest of the room is already driving in state 7, retail loops for 45 seconds
// (0xAFC8 ms) waiting for the host to re-enter state 5 and then calls DisconnectSession(0x0B), kicking the
// player solo into a frozen car! Skip this blocking network barrier during local garage return.
X86_EXTERN_FUNC(__imp__sub_001AD9D0);
X86_FUNC(sub_001AD9D0) {
    if (g_returning_from_garage) {
        const uint32_t target_state = R32(ctx.esp + 4);
        LOGI("net_garage: skipped blocking System Link state barrier (%u) during local garage return", target_state);
        Return(ctx, 0, 2);
        return;
    }
    __imp__sub_001AD9D0(ctx, base);
}

// Garage entry trigger callback, thiscall(arg0, arg1), ret 8 (vtable 0x46B8A0 +0x20).
X86_EXTERN_FUNC(__imp__sub_001E2F70);
X86_FUNC(sub_001E2F70) {
    if (!IsNetworkGame()) {
        __imp__sub_001E2F70(ctx, base);
        return;
    }
    if (!party::GetOptions().street_garage || !IsOpenCityMode() || g_restore_cooldown > 0) {
        Return(ctx, 0, 2);
        return;
    }
    std::array<float, 3> car_pos{}, door_pos{};
    uint32_t door_prop = 0;
    float dist = 999.0f;
    if (!ReadLocalCarPos(car_pos) || !NearestGarageDoor(car_pos, door_prop, door_pos, dist) || dist > 20.0f) {
        Return(ctx, 0, 2);
        return;
    }
    const std::array<float, 3>& outside_ref = (g_approach_door == door_prop) ? g_approach_pos : car_pos;
    SaveReturnOutside(outside_ref, door_pos);
    g_approach_door = 0;
    g_restore_cooldown = 180;
    party::NotifyEnteringGarage();
    LOGI("net_garage: local player entering garage via trigger (city %u)", unsigned(g_return.city));
    // Force return mode 1 and match trigger city to current city so Exit Garage returns directly to the shared city
    // (stage 6 -> 2) instead of FrontEnd (0x16) or a single-player city-transfer prompt.
    const uint32_t trig = ctx.ecx;
    const uint32_t saved_rules = R32(kGameRules);
    const uint32_t saved_trig_city = trig ? R32(trig + 0x54) : 0u;
    W32(kGameRules, 1);
    if (trig) W32(trig + 0x54, CurrentCity());
    __imp__sub_001E2F70(ctx, base);
    if (trig) W32(trig + 0x54, saved_trig_city);
    W32(kGameRules, saved_rules);
}

namespace net_garage {

void Tick(X86Context& ctx, uint32_t stage, uint32_t screen) {
    if (g_restore_cooldown > 0) --g_restore_cooldown;
    std::array<float, 3> pos{};
    const bool has_pos = ReadLocalCarPos(pos);
    const uint8_t city = CurrentCity();
    const uint8_t rules = uint8_t(R32(kGameRules));

    // Automatically connect everyone in a System Link session to the same F10 Party (even if they joined via
    // Rede -> Entrar without using Connect by IP or opening F10).
    const bool in_net_lobby = (screen == 38 || screen == 47 || IsNetworkGame());
    if (in_net_lobby && !party::Active()) {
        const uint32_t mgr = R32(kNetManager);
        const uint32_t local_id = mgr ? R32(mgr + 0x10) : 0xFFFFFFFFu;
        const uint32_t host_id = mgr ? R32(mgr + 0x18) : 0xFFFFFFFFu;
        if (mgr && local_id != 0xFFFFFFFFu && local_id == host_id) {
            if (!g_auto_party_hosted) {
                g_auto_party_hosted = true;
                LOGR("net_garage: auto-hosting PC Party for System Link host");
                party::Host(app::Get().bind_ip);
            }
        } else if (uint32_t peer = xnet::RemotePeer(); peer && peer != g_auto_party_peer) {
            g_auto_party_peer = peer;
            char ip[24];
            std::snprintf(ip, sizeof(ip), "%u.%u.%u.%u", peer & 0xFF, (peer >> 8) & 0xFF, (peer >> 16) & 0xFF,
                          (peer >> 24) & 0xFF);
            LOGR("net_garage: auto-joining PC Party at System Link host %s", ip);
            party::Join(ip);
        }
    } else if (!in_net_lobby) {
        g_auto_party_peer = 0;
        g_auto_party_hosted = false;
    }

    using enum party::Presence;
    const party::Presence presence = stage == menus::kGarage     ? Garage
                                     : stage == kCityStage       ? (screen ? Paused : Driving)
                                     : stage == menus::kFrontEnd ? Menu
                                                                 : Loading;
    party::UpdateLocal(presence, city, rules, pos, {});

    if (stage == menus::kGarage) {
        g_was_in_garage = true;
        g_opened_door = 0;
    } else if (g_was_in_garage && stage != 4) {
        g_was_in_garage = false;
        party::NotifyExitingGarage();
    }

    // Restore the saved multiplayer kGameRules (e.g. 1 or 2) once back in the city stage (never force it in FrontEnd).
    if (g_mp_saved.restore_rules && stage != menus::kGarage && stage != 4) {
        if (stage == kCityStage) {
            if (R32(kGameRules) != g_mp_saved.rules) {
                W32(kGameRules, g_mp_saved.rules);
                LOGI("net_garage: restored kGameRules=%u after garage exit (stage=%u)", g_mp_saved.rules, stage);
            }
            g_mp_saved.restore_rules = false;
            g_mp_saved.valid = false;
        } else {
            g_mp_saved.restore_rules = false;
            g_mp_saved.valid = false;
        }
    }

    if (g_returning_from_garage && (stage == kCityStage || stage == menus::kFrontEnd)) {
        if (stage == kCityStage) {
            // Ensure local car sim is never left hold-locked ([sim + 0x15C] & 1) after a local garage reload.
            const uint32_t root = R32(kPlayerRoot);
            const uint32_t cfg = R32(kGameConfig);
            const uint32_t local = (cfg && G<uint8_t>(cfg + 0x108)) ? std::min<uint32_t>(R32(cfg + 0x3D8), 7u) : 0u;
            const uint32_t lp = root ? R32(root + 8 + local * 4) : 0;
            const uint32_t car = city_parts::Filled(lp) ? R32(lp + 0x14) : 0;
            const uint32_t sim = city_parts::Filled(car) ? R32(car + 0x08) : 0;
            if (city_parts::Filled(sim) && (R32(sim + 0x15C) & 1u) != 0) {
                ThisCall(ctx, 0x120EE0, sim, {0});
                LOGI("net_garage: cleared sim hold lock for local slot %u after garage return", local);
            }
            if (LocalCarPosVa() != 0) g_returning_from_garage = false;
        } else {
            g_returning_from_garage = false;
        }
    }

    if (!IsNetworkGame() || stage != kCityStage) {
        g_opened_door = 0;
        g_has_prev_pos = false;
        if (stage != kCityStage && !net_menu::IsLoadingNetworkSession()) g_garage_bays.clear();
        return;
    }

    // Restore car position outside the garage once back in the shared city.
    if (g_return.valid && !screen && city == g_return.city) {
        if (const uint32_t va = LocalCarPosVa()) {
            G<float>(va) = g_return.pos[0];
            G<float>(va + 4) = g_return.pos[1];
            G<float>(va + 8) = g_return.pos[2];
            g_restore_cooldown = 180;
            g_has_prev_pos = false;
            LOGI("net_garage: restored car outside garage at (%.1f, %.1f, %.1f)", g_return.pos[0], g_return.pos[1],
                 g_return.pos[2]);
            g_return.valid = false;
            return;
        }
    }

    // Street garage door proximity opener & physical doorway threshold crossing in multiplayer Cruise / Co-op Career.
    // Never teleports prematurely from the street outside: the player MUST physically drive across the open
    // garage doorway threshold plane into the interior bay.
    if (!screen && has_pos && IsOpenCityMode() && party::GetOptions().street_garage && g_restore_cooldown == 0) {
        uint32_t door_prop = 0;
        std::array<float, 3> door_pos{};
        float dist = 999.0f;
        if (NearestGarageDoor(pos, door_prop, door_pos, dist)) {
            if (dist >= 5.0f && dist < 34.0f) {
                g_approach_door = door_prop;
                g_approach_pos = pos;
            }
            if (dist < 30.0f && g_opened_door != door_prop) {
                g_opened_door = door_prop;
                ThisCall(ctx, kAnimPropPlay, door_prop, {4, 0});
                LOGI("net_garage: opened street garage door (dist %.1f m)", dist);
            }
            if (g_opened_door == door_prop && dist < 16.0f && std::fabs(pos[1] - door_pos[1]) < 8.0f) {
                std::array<float, 3> line_a{}, line_b{};
                if (DoorwayLineForProp(ctx, door_prop, door_pos, line_a, line_b)) {
                    bool entered_bay = false;
                    const char* reason = "doorway crossing";
                    if (g_has_prev_pos && SegmentsIntersect2D(g_prev_car_pos[0], g_prev_car_pos[2], pos[0], pos[2],
                                                              line_a[0], line_a[2], line_b[0], line_b[2])) {
                        entered_bay = true;
                    } else if (g_approach_door == door_prop) {
                        // Also check if car is physically on the opposite side of the doorway line from the street
                        // approach point, inside the lateral door frame, and at least 1.0m into the interior bay.
                        const float dx = line_b[0] - line_a[0];
                        const float dz = line_b[2] - line_a[2];
                        const float seg_len = std::sqrt(dx * dx + dz * dz);
                        if (seg_len > 0.5f) {
                            const float ap_side =
                                Cross2D(dx, dz, g_approach_pos[0] - line_a[0], g_approach_pos[2] - line_a[2]);
                            const float cur_side = Cross2D(dx, dz, pos[0] - line_a[0], pos[2] - line_a[2]);
                            const float proj_t =
                                ((pos[0] - line_a[0]) * dx + (pos[2] - line_a[2]) * dz) / (seg_len * seg_len);
                            const float perp_dist = std::fabs(cur_side) / seg_len;
                            if ((ap_side > 0.0f && cur_side < 0.0f || ap_side < 0.0f && cur_side > 0.0f) &&
                                proj_t >= -0.15f && proj_t <= 1.15f && perp_dist >= 0.6f && perp_dist <= 11.0f) {
                                entered_bay = true;
                                reason = "bay interior plane";
                            }
                        }
                    }
                    if (entered_bay) {
                        EnterGarageFromBay(ctx, door_prop, door_pos, pos, reason);
                        g_has_prev_pos = false;
                        return;
                    }
                }
            }
        }
    }
    if (has_pos) {
        g_prev_car_pos = pos;
        g_has_prev_pos = true;
    } else {
        g_has_prev_pos = false;
    }

    // Apply remote peers' updated Garage vehicle configs (0x108 bytes) so newly bought/customized cars appear
    // visually in 3D on every peer's screen via a seamless ~1.8s local reload (keeping System Link connected).
    if (!party::Active()) {
        g_vehicle_seq_synced = false;
        g_seen_vehicle_seq.fill(0);
    } else {
        const party::Room room = party::Snapshot();
        if (!g_vehicle_seq_synced) {
            g_vehicle_seq_synced = true;
            for (unsigned i = 0; i < party::kCapacity; ++i) g_seen_vehicle_seq[i] = room.vehicles[i].seq;
        } else {
            const uint32_t cfg = R32(kGameConfig);
            const uint32_t next = R32(kGameConfigNext);
            const uint32_t local_game_slot = cfg ? std::min<uint32_t>(R32(cfg + 0x3D8), kMaxPlayers - 1) : 0u;
            bool need_visual_reload = false;
            unsigned updated_party_slot = party::kNoSlot;

            for (unsigned i = 0; i < party::kCapacity; ++i) {
                const auto& vs = room.vehicles[i];
                if (!vs.valid || vs.seq == g_seen_vehicle_seq[i]) continue;
                g_seen_vehicle_seq[i] = vs.seq;
                if (i == room.local || vs.game_slot >= kMaxPlayers || vs.game_slot == local_game_slot) continue;

                const uint32_t gs = vs.game_slot;
                bool bytes_changed = true;
                if (cfg) {
                    if (const uint32_t cur_ptr = R32(cfg + 0x120 + gs * kPlayerStride); city_parts::Filled(cur_ptr)) {
                        bytes_changed = (std::memcmp(HostPtr(cur_ptr), vs.data.data(), kVehicleStride) != 0);
                        std::memcpy(HostPtr(cur_ptr), vs.data.data(), kVehicleStride);
                    }
                }
                if (next) {
                    if (const uint32_t nxt_ptr = R32(next + 0x120 + gs * kPlayerStride); city_parts::Filled(nxt_ptr)) {
                        std::memcpy(HostPtr(nxt_ptr), vs.data.data(), kVehicleStride);
                    }
                }
                G<uint8_t>(kUseArcade + gs) = vs.use_arcade;
                G<int16_t>(kSelectedCar + gs * 2) = vs.sel_car;
                LOGI("net_garage: applied remote vehicle update from P%u (game_slot=%u, changed=%s)", i + 1, gs,
                     bytes_changed ? "yes" : "no");
                if (bytes_changed) {
                    need_visual_reload = true;
                    updated_party_slot = i;
                }
            }

            if (need_visual_reload && IsOpenCityMode() && !screen && !g_returning_from_garage &&
                !wide_picture::Loading() && cfg && next) {
                if (has_pos) g_return = {true, city, pos};
                // Copy active GameConfig -> GameConfigNext while preserving live vehicle heap pointers.
                std::array<uint32_t, kMaxPlayers> live_ptrs{};
                for (uint32_t j = 0; j < kMaxPlayers; ++j) live_ptrs[j] = R32(next + 0x120 + j * kPlayerStride);
                std::memcpy(HostPtr(next), HostPtr(cfg), kCfgSize);
                for (uint32_t j = 0; j < kMaxPlayers; ++j) {
                    W32(next + 0x120 + j * kPlayerStride, live_ptrs[j]);
                    const uint32_t src_v = R32(cfg + 0x120 + j * kPlayerStride);
                    if (live_ptrs[j] && city_parts::Filled(src_v)) {
                        std::memcpy(HostPtr(live_ptrs[j]), HostPtr(src_v), kVehicleStride);
                    }
                }
                g_returning_from_garage = true;
                if (const uint32_t mgr = R32(kStageMgr)) {
                    const bool pt = language::Translated();
                    char msg[96];
                    std::snprintf(msg, sizeof(msg),
                                  pt ? "Player %u saiu da garagem com outro carro. Atualizando visual..."
                                     : "Player %u exited the garage in a different car. Updating visuals...",
                                  updated_party_slot + 1);
                    party::PostNotice(pt ? "CARRO ATUALIZADO" : "VEHICLE UPDATED", msg, true);
                    LOGI("net_garage: triggering seamless local city reload to render P%u's new car",
                         updated_party_slot + 1);
                    const uint32_t vtbl = R32(mgr);
                    ThisCall(ctx, R32(vtbl + 4), mgr, {8});  // Unload current city
                    ThisCall(ctx, R32(vtbl + 4), mgr, {6});  // Load kGameConfigNext with updated car
                }
            }
        }
    }
}

ReturnPoint SavedReturn() { return g_return; }
void ClearReturn() { g_return = {}; }

}  // namespace net_garage
