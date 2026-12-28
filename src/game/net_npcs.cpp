// Shared city NPCs (traffic and pedestrians) in multiplayer Cruise: enables the native pedestrian and traffic
// subsystems when shared_npcs is active, broadcasts active actors from the party's city authority, and drives
// non-authority peers' actors smoothly toward the authoritative states.
#include "game/net_npcs.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

#include "common/party.h"
#include "common/party_npcs.h"
#include "core/log.h"
#include "game/city_parts.h"
#include "game/menus.h"
#include "xdk/hle.h"

using namespace kernel;
using city_parts::Read;
using menus::ThisCall;

namespace {

constexpr uint32_t kGameConfig = 0x53F2E0;  // +0 city, +0x108 network, +0x10A traffic, +0x10C peds, +0x10F area
constexpr uint32_t kCityStage = 2;

// Traffic drawing layout (verified in people_falls.cpp and out/network_world.py).
constexpr uint32_t kTrafficVtable = 0x44D1B4;
constexpr uint32_t kTrafficAxes = 0x24;  // right (+0x24), up (+0x30), forward (+0x3C), pos (+0x48)
constexpr uint32_t kTrafficPos = 0x48;

// Traffic manager fields (verified in 0x6CC90 disassembly).
constexpr uint32_t kTrafficCapNetA = 0x78;
constexpr uint32_t kTrafficCapNetB = 0x7C;
constexpr uint32_t kTrafficDisabled = 0x144;

// Pedestrian list and actor layout (verified in people_falls.cpp).
constexpr uint32_t kPeopleList = 0x4, kPeopleCount = 0x8;
constexpr uint32_t kPersonMatrix = 0xE4;
constexpr uint32_t kPersonPlace = 0x108;
constexpr uint32_t kPersonHeading = 0x114;
constexpr uint32_t kPersonFlags = 0x148;
constexpr uint32_t kPersonInCell = 0x4;
constexpr uint32_t kCells = 0x5587D8, kMoveCell = 0x2B74B0, kSetDetail = 0x223A30;

std::vector<party_npcs::TrafficState> g_auth_traffic;
std::vector<party_npcs::PedState> g_auth_peds;
std::unordered_map<uint32_t, uint16_t> g_traffic_ids;
std::unordered_map<uint32_t, uint16_t> g_ped_ids;
uint16_t g_next_traffic_id = 1;
uint16_t g_next_ped_id = 1;

bool IsNetworkGame() {
    const uint32_t cfg = R32(kGameConfig);
    return cfg && G<uint8_t>(cfg + 0x108) != 0;
}

uint8_t CurrentCity() {
    const uint32_t cfg = R32(kGameConfig);
    return cfg ? uint8_t(R32(cfg)) : party::kNoCity;
}

bool SharedActive() { return IsNetworkGame() && party::Active() && party::GetOptions().shared_npcs; }

uint16_t IdFor(std::unordered_map<uint32_t, uint16_t>& map, uint16_t& next_id, uint32_t ptr) {
    auto it = map.find(ptr);
    if (it != map.end()) return it->second;
    const uint16_t id = next_id ? next_id++ : (next_id = 2, 1);
    map.emplace(ptr, id);
    return id;
}

float Lerp(float a, float b, float t) { return a + (b - a) * t; }

void WriteTrafficPose(uint32_t drawing, const party_npcs::TrafficState& target) {
    const float cur_x = GF(drawing + kTrafficPos);
    const float cur_y = GF(drawing + kTrafficPos + 4);
    const float cur_z = GF(drawing + kTrafficPos + 8);
    const float dx = target.pos[0] - cur_x;
    const float dy = target.pos[1] - cur_y;
    const float dz = target.pos[2] - cur_z;
    const float d2 = dx * dx + dy * dy + dz * dz;
    // Snap when newly assigned or far away; smoothly blend when tracking closely.
    const float t = d2 > 400.0f ? 1.0f : 0.35f;

    G<float>(drawing + kTrafficPos) = Lerp(cur_x, target.pos[0], t);
    G<float>(drawing + kTrafficPos + 4) = Lerp(cur_y, target.pos[1], t);
    G<float>(drawing + kTrafficPos + 8) = Lerp(cur_z, target.pos[2], t);

    // Reconstruct orthonormal right/up/forward basis from authoritative forward vector.
    float fx = target.forward[0], fy = target.forward[1], fz = target.forward[2];
    const float flen = std::sqrt(fx * fx + fy * fy + fz * fz);
    if (flen > 0.01f) {
        fx /= flen;
        fy /= flen;
        fz /= flen;
        float rx = fz, rz = -fx;
        const float rlen = std::sqrt(rx * rx + rz * rz);
        if (rlen > 0.01f) {
            rx /= rlen;
            rz /= rlen;
            G<float>(drawing + kTrafficAxes) = rx;
            G<float>(drawing + kTrafficAxes + 4) = 0.0f;
            G<float>(drawing + kTrafficAxes + 8) = rz;
            G<float>(drawing + kTrafficAxes + 12) = 0.0f;
            G<float>(drawing + kTrafficAxes + 16) = 1.0f;
            G<float>(drawing + kTrafficAxes + 20) = 0.0f;
            G<float>(drawing + kTrafficAxes + 24) = fx;
            G<float>(drawing + kTrafficAxes + 28) = fy;
            G<float>(drawing + kTrafficAxes + 32) = fz;
        }
    }
}

void SyncTraffic() {
    if (!SharedActive()) return;
    std::vector<uint32_t> drawings;
    city_parts::ForEach(city_parts::kTraffic, kTrafficVtable, [&](uint32_t it) { drawings.push_back(it); });

    if (party::IsCityAuthority()) {
        g_auth_traffic.clear();
        const size_t cap = std::min<size_t>(party::GetOptions().traffic_cap, party_npcs::kMaxTraffic);
        for (uint32_t it : drawings) {
            if (g_auth_traffic.size() >= cap) break;
            const auto pos = Read(it + kTrafficPos);
            const auto fwd = Read(it + kTrafficAxes + 24);
            g_auth_traffic.push_back({.net_id = IdFor(g_traffic_ids, g_next_traffic_id, it),
                                      .flags = 1,
                                      .pos = {pos[0], pos[1], pos[2]},
                                      .forward = {fwd[0], fwd[1], fwd[2]},
                                      .speed = 0.0f});
        }
        party_npcs::PublishAuthority(CurrentCity(), g_auth_traffic, g_auth_peds);
        return;
    }

    const auto& remote = party_npcs::LatestRemote();
    if (!remote.valid || remote.city != CurrentCity() || remote.traffic.empty()) return;
    const size_t count = std::min(drawings.size(), remote.traffic.size());
    for (size_t i = 0; i < count; ++i) WriteTrafficPose(drawings[i], remote.traffic[i]);
}

}  // namespace

// Hook at 0x29C99 (on_true = 0x29CA3): enable pedestrian and traffic flags during multiplayer Cruise city init.
bool AllowMultiplayerPedestrians(X86Context& ctx, uint8_t*) {
    if (!IsNetworkGame() || !party::GetOptions().shared_npcs) return false;
    const uint32_t cfg = R32(kGameConfig);
    if (!cfg) return false;
    G<uint8_t>(cfg + 0x10A) = 1;  // traffic
    G<uint8_t>(cfg + 0x10C) = 1;  // pedestrians
    G<uint8_t>(cfg + 0x10F) = 1;  // city ambient/ped area
    // Ensure the AI road graph (0x5587E0) exists before 0x6DA35 loads the city traffic pack (which reads [0x5587E0]+0x3C
    // at 0x83767). On garage return 0x29D31 skips loading it when isNetworkGame == 1 and kGameRules != 3.
    if (R32(0x5587E0) == 0) {
        if (const uint32_t mem = CallGuest(ctx, 0x1B3B90, {0x64})) {
            ThisCall(ctx, 0x2B8B20, mem, {});
            if (const uint32_t graph = R32(0x5587E0)) {
                const uint32_t city_name = CallGuest(ctx, 0x2693F0, {});
                ThisCall(ctx, 0x2BA1B0, graph, {city_name, 1});
                LOGI("net_npcs: loaded AI road graph (0x%08X) before city traffic pack", graph);
            }
        }
    }
    LOGI("net_npcs: enabled traffic and pedestrian area for multiplayer Cruise");
    return true;
}

// Nearest player in front of this AI actor within max_dist_sq: thiscall(float max_dist_sq), ret 4.
// Retail 0x1E9E51 loops i = 0..[cfg+0x4C] (maxP, e.g. 4 in multiplayer) and dereferences GetPlayer(i) (0x2BF570)
// without checking for NULL — crashing with 0xC0000005 when an empty or finished slot is NULL at race finish.
X86_FUNC(sub_001E9D70) {
    const uint32_t self = ctx.ecx;
    const float max_dist_sq = GF(ctx.esp + 4);
    const uint32_t self_obj = self ? R32(self + 0x0C) : 0;
    const uint32_t self_holder = self_obj ? R32(self_obj + 0x20) : 0;
    const uint32_t self_body = self_holder ? R32(self_holder + 0x1C) : 0;
    if (!self_body) {
        Return(ctx, 0, 1);
        return;
    }

    float fx = -GF(self_body + 0x28);
    float fy = -GF(self_body + 0x2C);
    float fz = -GF(self_body + 0x30);
    const float flen_sq = fx * fx + fy * fy + fz * fz;
    if (flen_sq > GF(0x44CDCC)) {
        const float inv = (flen_sq > 0.0f) ? (GF(0x447C1C) / std::sqrt(flen_sq)) : 0.0f;
        fx *= inv;
        fy *= inv;
        fz *= inv;
    } else {
        fx = GF(0x447C1C);
        fy = 0.0f;
        fz = 0.0f;
    }

    const float sx = GF(self_body + 0x34);
    const float sy = GF(self_body + 0x38);
    const float sz = GF(self_body + 0x3C);
    const float min_dot = GF(0x46BDEC);
    const uint32_t cfg = R32(kGameConfig);
    const int32_t count = cfg ? int32_t(R32(cfg + 0x4C)) : 0;

    float best_d2 = max_dist_sq;
    uint32_t best = 0;
    for (int32_t i = 0; i < count; ++i) {
        const uint32_t player = CallGuest(ctx, 0x2BF570, {uint32_t(i)});
        if (!player) continue;
        const uint32_t vt = R32(player);
        if (!vt) continue;
        const uint32_t get_mat = R32(vt + 4);
        if (!get_mat) continue;
        const uint32_t mat = ThisCall(ctx, get_mat, player, {});
        if (!mat) continue;

        const float dx = GF(mat + 0x24) - sx;
        const float dy = GF(mat + 0x28) - sy;
        const float dz = GF(mat + 0x2C) - sz;
        const float dot = dx * fx + dy * fy + dz * fz;
        if (dot <= min_dot) continue;
        const float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < best_d2) {
            best_d2 = d2;
            best = player;
        }
    }
    Return(ctx, best, 1);
}

// Player matrix getter: thiscall(), ret 0.
// In multiplayer, 0x226900 loops over [0x558814]+0x28 slots and passes GetPlayer(i) to 0x2C84D0; an empty or
// disconnected slot (e.g. when the host leaves) has NULL player or NULL [player+0x14], causing __imp__sub_002C84D0
// to dereference GetPlayer(0) -> NULL. Guard all null cases and fall back to any valid player or a safe dummy matrix.
X86_EXTERN_FUNC(__imp__sub_002C84D0);
X86_FUNC(sub_002C84D0) {
    const uint32_t car = ctx.ecx ? R32(ctx.ecx + 0x14) : 0;
    const uint32_t body = car ? R32(car + 0x1C) : 0;
    if (!ctx.ecx || !car || !body) {
        const uint32_t root = R32(0x558814);
        const uint32_t cfg = R32(kGameConfig);
        const uint32_t local = (cfg && G<uint8_t>(cfg + 0x108)) ? R32(cfg + 0x3D8) : 0;
        uint32_t mat = 0;
        if (root) {
            for (uint32_t idx : {local, 0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u}) {
                const uint32_t p = ThisCall(ctx, 0x2BD910, root, {idx});
                if (!p) continue;
                if (const uint32_t c = R32(p + 0x14)) {
                    if (const uint32_t b = R32(c + 0x1C)) {
                        mat = b + 0x10;
                        break;
                    }
                }
            }
        }
        if (!mat) {
            static uint32_t dummy_mat = 0;
            if (!dummy_mat) {
                dummy_mat = CallGuest(ctx, 0x1B3B90, {64});
                if (dummy_mat) std::memset(HostPtr(dummy_mat), 0, 64);
            }
            mat = dummy_mat;
        }
        Return(ctx, mat, 0);
        return;
    }
    __imp__sub_002C84D0(ctx, base);
}

// Nearest player to XZ point with distance squared and scaled speed: ret 12 (pos, out_dist_sq, out_speed).
// In multiplayer when a peer/host disconnects (e.g. ALT+F4), GetPlayer(i) becomes NULL. Retail 0x226900
// never skips NULL slots, so even with sub_002C84D0 guarded it can select the NULL slot as best_idx and crash
// reading [0x00000014] at 0x226957 (confirmed by crash dump ReClub 3.2026.12.28_17.57.04.dmp).
X86_FUNC(sub_002268D0) {
    const uint32_t pos_va = R32(ctx.esp + 4);
    const uint32_t out_dist_sq_va = R32(ctx.esp + 8);
    const uint32_t out_speed_va = R32(ctx.esp + 12);
    const uint32_t root = R32(0x558814);
    const int32_t count = root ? int32_t(R32(root + 0x28)) : 0;

    float best_d2 = GF(0x44B5AC);
    uint32_t best_player = 0;
    uint32_t best_mat = 0;
    if (pos_va && root && count > 0) {
        const float px = GF(pos_va);
        const float pz = GF(pos_va + 8);
        for (int32_t i = 0; i < count; ++i) {
            const uint32_t p = ThisCall(ctx, 0x2BD910, root, {uint32_t(i)});
            if (!p) continue;
            const uint32_t car = R32(p + 0x14);
            const uint32_t body = car ? R32(car + 0x1C) : 0;
            if (!car || !body) continue;
            const uint32_t mat = body + 0x10;
            const float dx = GF(mat + 0x24) - px;
            const float dz = GF(mat + 0x2C) - pz;
            const float d2 = dx * dx + dz * dz;
            if (d2 < best_d2) {
                best_d2 = d2;
                best_player = p;
                best_mat = mat;
            }
        }
    }

    if (out_dist_sq_va) G<float>(out_dist_sq_va) = best_d2;
    if (out_speed_va) {
        float speed = 0.0f;
        if (best_player) {
            const uint32_t car = R32(best_player + 0x14);
            const uint32_t sim = car ? R32(car + 0x08) : 0;
            if (sim) speed = GF(sim + 0xB0) * GF(0x44CFD0);
        }
        G<float>(out_speed_va) = speed;
    }

    if (!best_mat) {
        static uint32_t dummy_mat = 0;
        if (!dummy_mat) {
            dummy_mat = CallGuest(ctx, 0x1B3B90, {64});
            if (dummy_mat) std::memset(HostPtr(dummy_mat), 0, 64);
        }
        best_mat = dummy_mat;
    }
    Return(ctx, best_mat, 3);
}

// Pedestrian area initialization: cdecl(), ret 0.
X86_EXTERN_FUNC(__imp__sub_00223310);
X86_FUNC(sub_00223310) {
    if (IsNetworkGame() && party::GetOptions().shared_npcs) {
        if (const uint32_t cfg = R32(kGameConfig)) {
            G<uint8_t>(cfg + 0x10C) = 1;
            G<uint8_t>(cfg + 0x10F) = 1;
        }
    }
    __imp__sub_00223310(ctx, base);
}

// Traffic pool allocator: thiscall(count), ret 4.
// Called from both 0x1CDB47 and 0x1D702B; in System Link Cruise count is 0, so replace 0 with traffic_cap.
X86_EXTERN_FUNC(__imp__sub_0006D8B0);
X86_FUNC(sub_0006D8B0) {
    if (IsNetworkGame() && party::GetOptions().shared_npcs && R32(ctx.esp + 4) == 0) {
        const uint32_t cap = std::clamp<uint32_t>(party::GetOptions().traffic_cap, 4, party_npcs::kMaxTraffic);
        W32(ctx.esp + 4, cap);
        LOGI("net_npcs: allocated %u shared traffic slots (0x6D8B0)", cap);
    }
    __imp__sub_0006D8B0(ctx, base);
}

// Traffic pool allocation & spawn on city load: thiscall(), ret 0.
// In System Link Cruise [ecx + 0x788] (traffic count) is 0, causing 0x6D8B0 to allocate 0 traffic cars.
// Populate it from party::GetOptions().traffic_cap when shared_npcs is enabled (respecting Traffic: None in races).
X86_EXTERN_FUNC(__imp__sub_001CDB30);
X86_FUNC(sub_001CDB30) {
    const uint32_t cfg = R32(kGameConfig);
    const bool allow_traffic =
        cfg && (R32(cfg + 0x18) == 0 || R32(cfg + 0x18) == 1 || (G<uint8_t>(cfg + 0x10B) != 0 && R32(cfg + 0x0C) != 0));
    if (IsNetworkGame() && party::GetOptions().shared_npcs && allow_traffic && ctx.ecx) {
        if (G<uint16_t>(ctx.ecx + 0x788) == 0) {
            const uint16_t cap =
                uint16_t(std::clamp<uint32_t>(party::GetOptions().traffic_cap, 4, party_npcs::kMaxTraffic));
            G<uint16_t>(ctx.ecx + 0x788) = cap;
            LOGI("net_npcs: allocated %u shared traffic slots for multiplayer city", unsigned(cap));
        }
    }
    __imp__sub_001CDB30(ctx, base);
}

// Traffic manager per-frame update/spawn: thiscall(), ret 0.
X86_EXTERN_FUNC(__imp__sub_0006CC90);
X86_FUNC(sub_0006CC90) {
    const uint32_t mgr = ctx.ecx;
    const uint32_t cfg = R32(kGameConfig);
    const bool allow_traffic =
        cfg && (R32(cfg + 0x18) == 0 || R32(cfg + 0x18) == 1 || (G<uint8_t>(cfg + 0x10B) != 0 && R32(cfg + 0x0C) != 0));
    if (IsNetworkGame() && party::GetOptions().shared_npcs && allow_traffic && mgr) {
        const uint32_t cap = std::clamp<uint32_t>(party::GetOptions().traffic_cap, 1, party_npcs::kMaxTraffic);
        G<uint8_t>(mgr + kTrafficDisabled) = 0;
        G<uint32_t>(mgr + kTrafficCapNetA) = cap;
        G<uint32_t>(mgr + kTrafficCapNetB) = cap;
    }
    __imp__sub_0006CC90(ctx, base);
    // Do NOT overwrite guest traffic drawings by raw array index: when host and guest spawn different
    // models/counts or drive in different areas of the city, index-based pose copying teleports and spins
    // local cars wildly. Each peer simulates native traffic around its own bubble until deterministic
    // actor-ID spawning is implemented, while party_npcs::Pump() continues carrying 40 Hz player car sync.
}

namespace net_npcs {

void Tick(uint32_t stage, uint32_t) {
    party_npcs::Pump();
    if (stage != kCityStage) {
        g_auth_traffic.clear();
        g_auth_peds.clear();
        g_traffic_ids.clear();
        g_ped_ids.clear();
    }
}

void SyncPeople(X86Context&, uint32_t) {
    // Same as traffic above: keep each peer's native pedestrian simulation running cleanly around its own car
    // instead of teleporting mismatched pedestrians across the city by array index.
}

void Reset() {
    g_auth_traffic.clear();
    g_auth_peds.clear();
    g_traffic_ids.clear();
    g_ped_ids.clear();
    party_npcs::Reset();
}

}  // namespace net_npcs
