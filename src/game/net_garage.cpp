// Street garage access in multiplayer: opens the animated garage door on approach, transitions the local player
// into the garage when driving into the bay, yields party city authority before leaving, and restores the car
// outside the garage upon returning to the shared city.
#include "game/net_garage.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "app/app.h"
#include "common/party.h"
#include "core/log.h"
#include "game/city_parts.h"
#include "game/menus.h"
#include "xdk/hle.h"

namespace xnet {
uint32_t RemotePeer();
}

using namespace kernel;
using menus::ThisCall;

namespace {

// Game configuration, stage manager, and player car position (see .claude/knowledge/game-internals.md).
constexpr uint32_t kGameConfig = 0x53F2E0;  // +0 city, +0x108 isNetworkGame
constexpr uint32_t kGameRules = 0x53F2D4;
constexpr uint32_t kStageMgr = 0x557ED0;
constexpr uint32_t kNetManager = 0x557EFC;  // +0x10 local id, +0x18 host id
constexpr uint32_t kPlayerRoot = 0x558814;  // [[p + 8] + 0x14] + 0x1C + 0x34 -> car Vec3
constexpr uint32_t kCityStage = 2;

// Native garage door animation and garage entry helpers (verified in 0x364D7C, 0x18C60F, 0x144180).
constexpr uint32_t kAnimPropPlay = 0x19C550;    // thiscall(state=4, reset=0) on anim_garagedoor prop
constexpr uint32_t kSaveReturnMode = 0x144180;  // cdecl(rules)
constexpr uint32_t kStageGarageReq = 0x12;      // [0x557ED0]->vtable[+4](0x12) enters Garage stage

// Prop vtables with world position at +0x48 vs +0x14 (verified by out/network_world.py).
constexpr uint32_t kPropVtableMatrixA = 0x4640B8;
constexpr uint32_t kPropVtableMatrixB = 0x464E48;

net_garage::ReturnPoint g_return{};
bool g_was_in_garage = false;
uint32_t g_opened_door = 0;
uint32_t g_restore_cooldown = 0;
uint32_t g_auto_party_peer = 0;
bool g_auto_party_hosted = false;

bool IsNetworkGame() {
    const uint32_t cfg = R32(kGameConfig);
    return cfg && G<uint8_t>(cfg + 0x108) != 0;
}

uint8_t CurrentCity() {
    const uint32_t cfg = R32(kGameConfig);
    return cfg ? uint8_t(R32(cfg)) : party::kNoCity;
}

uint32_t LocalCarPosVa() {
    const uint32_t root = R32(kPlayerRoot);
    if (!root) return 0;
    const uint32_t cfg = R32(kGameConfig);
    const uint32_t local = (cfg && G<uint8_t>(cfg + 0x108)) ? R32(cfg + 0x3D8) : 0;
    uint32_t p = R32(root + 8);
    if (local != 0) {
        // Player array starts at [root + 8] in single-player; use player slot pointer when local != 0.
        if (const uint32_t slot_p = R32(root + 8 + local * 4); city_parts::Filled(slot_p)) p = slot_p;
    }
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

bool NearestGarageDoor(const std::array<float, 3>& car_pos, uint32_t& door_prop, std::array<float, 3>& door_pos,
                       float& dist_out) {
    constexpr float kMaxDistSq = 35.0f * 35.0f;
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

}  // namespace

// Hook at 0x1CD838 (on_true = 0x1CD860): bypass the single-player gate so garage door openers (0x1E3140) and
// entry triggers (0x1E2DA0) are created in multiplayer Cruise when street_garage is enabled.
bool AllowMultiplayerGarageDoors(X86Context&, uint8_t*) {
    if (!IsNetworkGame() || !party::GetOptions().street_garage) return false;
    LOGI("net_garage: enabling street garage doors and triggers in multiplayer");
    return true;
}

// Garage door proximity check, thiscall(car), ret 4 (vtable 0x46B928 +0x10).
X86_EXTERN_FUNC(__imp__sub_001E2D60);
X86_EXTERN_FUNC(sub_00364C30);
X86_FUNC(sub_001E2D60) {
    if (!IsNetworkGame() || !party::GetOptions().street_garage) {
        __imp__sub_001E2D60(ctx, base);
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

// Garage entry trigger callback, thiscall(arg0, arg1), ret 8 (vtable 0x46B8A0 +0x20).
X86_EXTERN_FUNC(__imp__sub_001E2F70);
X86_FUNC(sub_001E2F70) {
    if (!IsNetworkGame()) {
        __imp__sub_001E2F70(ctx, base);
        return;
    }
    if (!party::GetOptions().street_garage || g_restore_cooldown > 0) {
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
    SaveReturnOutside(car_pos, door_pos);
    party::NotifyEnteringGarage();
    LOGI("net_garage: local player entering garage via trigger (city %u)", unsigned(g_return.city));
    // Force return mode 3 (ReloadCity = 0x16) so Exit Garage returns to the shared city instead of hanging in FrontEnd.
    const uint32_t saved_rules = R32(kGameRules);
    W32(kGameRules, 3);
    __imp__sub_001E2F70(ctx, base);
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

    if (!IsNetworkGame() || stage != kCityStage) {
        g_opened_door = 0;
        return;
    }

    // Restore car position outside the garage once back in the shared city.
    if (g_return.valid && !screen && city == g_return.city) {
        if (const uint32_t va = LocalCarPosVa()) {
            G<float>(va) = g_return.pos[0];
            G<float>(va + 4) = g_return.pos[1];
            G<float>(va + 8) = g_return.pos[2];
            g_restore_cooldown = 180;
            LOGI("net_garage: restored car outside garage at (%.1f, %.1f, %.1f)", g_return.pos[0], g_return.pos[1],
                 g_return.pos[2]);
            g_return.valid = false;
            return;
        }
    }

    // Street garage door proximity opener and bay entry in multiplayer (works for both host and guests).
    if (!screen && has_pos && party::GetOptions().street_garage && g_restore_cooldown == 0) {
        uint32_t door_prop = 0;
        std::array<float, 3> door_pos{};
        float dist = 999.0f;
        if (NearestGarageDoor(pos, door_prop, door_pos, dist)) {
            if (dist < 22.0f && g_opened_door != door_prop) {
                g_opened_door = door_prop;
                ThisCall(ctx, kAnimPropPlay, door_prop, {4, 0});
                LOGI("net_garage: opened street garage door (dist %.1f m)", dist);
            }
            if (dist < 9.5f) {
                SaveReturnOutside(pos, door_pos);
                party::NotifyEnteringGarage();
                g_restore_cooldown = 180;
                LOGI("net_garage: entering street garage (city %u, dist %.1f m)", unsigned(g_return.city), dist);
                if (const uint32_t mgr = R32(kStageMgr)) {
                    CallGuest(ctx, kSaveReturnMode, {3});  // 3 -> Exit Garage triggers ReloadCity (0x16)
                    ThisCall(ctx, R32(R32(mgr) + 4), mgr, {kStageGarageReq});
                }
            }
        }
    }
}

ReturnPoint SavedReturn() { return g_return; }
void ClearReturn() { g_return = {}; }

}  // namespace net_garage
