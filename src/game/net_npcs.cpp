// Shared city NPCs (authoritative traffic and pedestrians) in multiplayer Cruise/Career:
// - Enables native traffic and pedestrian subsystems when shared_npcs is active.
// - Host samples all active TrafficMgr slots (model, paint, lane, pose quaternion, velocity, speed, hit flag)
//   and broadcasts them atomically at 30 Hz in a single compact MCT1 UDP packet (< 900 bytes for 24 cars).
// - Guests suppress local traffic AI driving and local distance-despawn (sub_00080D10), spawn/despawn exact
//   matching vehicle models and colors via native TrafficMgr::SpawnCar (0x6AE40) / TrafficCar::Despawn (0x79AB0),
//   and smoothly drive every vehicle using sender-clock alignment, adaptive jitter buffering, cubic Hermite
//   position interpolation, unit quaternion Slerp, and short damped dead-reckoning.
#include "game/net_npcs.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "common/party.h"
#include "common/party_npcs.h"
#include "core/log.h"
#include "game/menus.h"
#include "xdk/hle.h"

using namespace kernel;
using menus::ThisCall;

namespace {

using Clock = std::chrono::steady_clock;
using Vec3 = std::array<float, 3>;
using Quat = std::array<float, 4>;  // (x, y, z, w)

constexpr uint32_t kGameConfig = 0x53F2E0;  // +0 city, +0x108 network, +0x10A traffic, +0x10C peds, +0x10F area
constexpr uint32_t kRoadGraph = 0x5587E0;   // +0x3C lanes array (stride 20 bytes)
constexpr uint32_t kCells = 0x5587D8;
constexpr uint32_t kCityStage = 2;

// TrafficMgr layout (verified in 0x6AE40, 0x6CC90, 0x75BC0).
constexpr uint32_t kTrafficModelTable = 0x30;
constexpr uint32_t kTrafficModelCount = 0x34;
constexpr uint32_t kTrafficCapNetA = 0x78;
constexpr uint32_t kTrafficCapNetB = 0x7C;
constexpr uint32_t kTrafficMaxCars = 0x12C;
constexpr uint32_t kTrafficCarsBase = 0x130;
constexpr uint32_t kTrafficDisabled = 0x144;
constexpr uint32_t kTrafficCarStride = 0x21C;

// TrafficCar offsets (drawing = car + 0x10; verified in 0x6A5C0, 0x71BA0, 0x75BC0, 0x79AB0, 0x80D10).
constexpr uint32_t kCarActiveHandle = 0x2C;  // uint16_t, 0xFFFF when inactive
constexpr uint32_t kCarRight = 0x34;         // Vec3 (drawing + 0x24)
constexpr uint32_t kCarUp = 0x40;            // Vec3 (drawing + 0x30)
constexpr uint32_t kCarRear = 0x4C;          // Vec3 (drawing + 0x3C, rearward axis)
constexpr uint32_t kCarPos = 0x58;           // Vec3 (drawing + 0x48)
constexpr uint32_t kCarKeepAliveA = 0xA8;    // uint32_t
constexpr uint32_t kCarKeepAliveB = 0xAD;    // uint8_t
constexpr uint32_t kCarAmbientFlag = 0xC4;   // uint32_t (1 when parked/ambient)
constexpr uint32_t kCarLanePos = 0xC8;       // Vec3
constexpr uint32_t kCarHeading = 0xD4;       // Vec3 (forward = -rear)
constexpr uint32_t kCarSpeed = 0xE0;         // float
constexpr uint32_t kCarBody = 0xEC;          // dynamic body pointer
constexpr uint32_t kCarLanePtr = 0xFC;       // road lane pointer
constexpr uint32_t kCarModelDef = 0x138;     // model_def* matching [mgr+0x30][model_idx]
constexpr uint32_t kCarHitPhys = 0x13C;      // non-null while colliding/flying
constexpr uint32_t kCarColorC = 0x16C;       // uint8_t color/variant index (0..7)
constexpr uint32_t kCarColorE = 0x16E;       // uint8_t paint variant (0..3)

constexpr uint32_t kFnSpawnTrafficCar = 0x6AE40;  // thiscall(slot, model_idx, lane_idx, dist, color_c), ret 0x14
constexpr uint32_t kFnUpdateLod = 0x71BA0;        // thiscall(), ret 0
constexpr uint32_t kFnDespawnCar = 0x79AB0;       // thiscall(), ret 0
constexpr uint32_t kFnUpdateHitPhys = 0x79BB0;    // thiscall(float dt), ret 4
constexpr uint32_t kFnMoveCell = 0x2B74B0;        // thiscall(actor*), ret 4

constexpr unsigned kMaxTraffic = party_npcs::kMaxTraffic;
constexpr unsigned kMaxTrafficSlots = party_npcs::kMaxTrafficSlots;
constexpr unsigned kTrafficHistorySize = 12;
constexpr float kSnapDistSq = 15.0f * 15.0f;

struct Pose {
    Vec3 right{1, 0, 0};
    Vec3 up{0, 1, 0};
    Vec3 rear{0, 0, 1};
    Vec3 pos{};
};

struct HostCarPrev {
    bool valid = false;
    uint8_t model_idx = 0xFF;
    uint8_t reset_gen = 0;
    double time_s = 0.0;
    Vec3 pos{};
    Vec3 vel{};
};

struct TrafficSample {
    double sender_s = 0.0;
    Vec3 pos{};
    Vec3 vel{};
    Quat quat{0, 0, 0, 1};
    float speed = 0.0f;
    uint8_t model_idx = 0;
    uint8_t color_packed = 0;
    uint8_t reset_gen = 0;
    uint16_t lane_idx = 0;
    uint8_t flags = 0;
};

struct GuestTrafficTrack {
    std::array<TrafficSample, kTrafficHistorySize> ring{};
    unsigned count = 0;
    unsigned head = 0;
    int32_t guest_slot = -1;
    uint8_t spawned_model = 0xFF;
    uint8_t spawned_color = 0;
    double last_seen_s = 0.0;
    double spawn_retry_after_s = 0.0;
    bool active = false;
};

uint32_t g_last_mgr = 0;
uint32_t g_host_epoch = 0;
std::array<HostCarPrev, kMaxTrafficSlots> g_host_prev{};
std::vector<party_npcs::TrafficCarState> g_host_cars_buf;

uint32_t g_guest_epoch = 0;
uint16_t g_guest_last_seq = 0;
bool g_guest_has_seq = false;
double g_guest_clock_offset_s = 0.0;
bool g_guest_has_clock = false;
double g_guest_last_sender_s = 0.0;
double g_guest_last_recv_s = 0.0;
double g_guest_jitter_s = 0.015;
std::array<GuestTrafficTrack, kMaxTrafficSlots> g_guest_tracks{};
std::vector<party_npcs::TrafficSnapshot> g_drain_buf;
unsigned g_guest_logged_synced = 0;
unsigned g_guest_expected_cars = 0;
uint16_t g_last_good_lane = 0;
bool g_has_good_lane = false;
unsigned g_guest_spawn_fail_logs = 0;

double NowSeconds() {
    using namespace std::chrono;
    return duration<double>(Clock::now().time_since_epoch()).count();
}

bool SeqNewer(uint16_t seq, uint16_t prev) { return int16_t(seq - prev) > 0; }

bool IsFiniteVec3(const Vec3& v) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }

Vec3 ReadVec3(uint32_t addr) { return {GF(addr), GF(addr + 4), GF(addr + 8)}; }

void WriteVec3(uint32_t addr, const Vec3& v) {
    G<float>(addr) = v[0];
    G<float>(addr + 4) = v[1];
    G<float>(addr + 8) = v[2];
}

float DistSq(const Vec3& a, const Vec3& b) {
    const float dx = a[0] - b[0];
    const float dy = a[1] - b[1];
    const float dz = a[2] - b[2];
    return dx * dx + dy * dy + dz * dz;
}

Vec3 Lerp(const Vec3& a, const Vec3& b, float t) {
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
}

Vec3 Hermite(const Vec3& p0, const Vec3& v0, const Vec3& p1, const Vec3& v1, float dt, float u) {
    const float u2 = u * u;
    const float u3 = u2 * u;
    const float h00 = 2.0f * u3 - 3.0f * u2 + 1.0f;
    const float h10 = u3 - 2.0f * u2 + u;
    const float h01 = -2.0f * u3 + 3.0f * u2;
    const float h11 = u3 - u2;
    Vec3 out{};
    for (int i = 0; i < 3; ++i) {
        out[size_t(i)] =
            h00 * p0[size_t(i)] + h10 * dt * v0[size_t(i)] + h01 * p1[size_t(i)] + h11 * dt * v1[size_t(i)];
    }
    return out;
}

Quat QuatNormalize(const Quat& q) {
    const float n2 = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
    if (!std::isfinite(n2) || n2 < 1e-12f) return {0.0f, 0.0f, 0.0f, 1.0f};
    const float inv = 1.0f / std::sqrt(n2);
    return {q[0] * inv, q[1] * inv, q[2] * inv, q[3] * inv};
}

Quat BasisToQuat(const Vec3& r, const Vec3& u, const Vec3& f) {
    const float m00 = r[0], m01 = u[0], m02 = f[0];
    const float m10 = r[1], m11 = u[1], m12 = f[1];
    const float m20 = r[2], m21 = u[2], m22 = f[2];
    const float trace = m00 + m11 + m22;
    Quat q{};
    if (trace > 0.0f) {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q = {(m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, 0.25f * s};
    } else if (m00 > m11 && m00 > m22) {
        const float s = std::sqrt(std::max(1e-6f, 1.0f + m00 - m11 - m22)) * 2.0f;
        q = {0.25f * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s};
    } else if (m11 > m22) {
        const float s = std::sqrt(std::max(1e-6f, 1.0f + m11 - m00 - m22)) * 2.0f;
        q = {(m01 + m10) / s, 0.25f * s, (m12 + m21) / s, (m02 - m20) / s};
    } else {
        const float s = std::sqrt(std::max(1e-6f, 1.0f + m22 - m00 - m11)) * 2.0f;
        q = {(m02 + m20) / s, (m12 + m21) / s, 0.25f * s, (m10 - m01) / s};
    }
    return QuatNormalize(q);
}

void QuatToBasis(const Quat& qin, Pose& out) {
    const Quat q = QuatNormalize(qin);
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    const float xx = x * x, yy = y * y, zz = z * z;
    const float xy = x * y, xz = x * z, yz = y * z;
    const float wx = w * x, wy = w * y, wz = w * z;
    out.right = {1.0f - 2.0f * (yy + zz), 2.0f * (xy + wz), 2.0f * (xz - wy)};
    out.up = {2.0f * (xy - wz), 1.0f - 2.0f * (xx + zz), 2.0f * (yz + wx)};
    out.rear = {2.0f * (xz + wy), 2.0f * (yz - wx), 1.0f - 2.0f * (xx + yy)};
}

Quat QuatSlerp(const Quat& a, const Quat& b_in, float t) {
    Quat b = b_in;
    float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    if (dot < 0.0f) {
        dot = -dot;
        for (float& c : b) c = -c;
    }
    if (dot > 0.9995f) {
        return QuatNormalize(
            {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t, a[3] + (b[3] - a[3]) * t});
    }
    const float theta = std::acos(std::clamp(dot, -1.0f, 1.0f));
    const float inv_sin = 1.0f / std::sin(theta);
    const float w0 = std::sin((1.0f - t) * theta) * inv_sin;
    const float w1 = std::sin(t * theta) * inv_sin;
    return QuatNormalize({w0 * a[0] + w1 * b[0], w0 * a[1] + w1 * b[1], w0 * a[2] + w1 * b[2], w0 * a[3] + w1 * b[3]});
}

bool IsNetworkGame() {
    const uint32_t cfg = R32(kGameConfig);
    return cfg && G<uint8_t>(cfg + 0x108) != 0;
}

uint8_t CurrentCity() {
    const uint32_t cfg = R32(kGameConfig);
    return cfg ? uint8_t(R32(cfg)) : party::kNoCity;
}

bool AllowTrafficMode() {
    const uint32_t cfg = R32(kGameConfig);
    if (!cfg) return false;
    const uint32_t mode = R32(cfg + 0x18);
    if (mode == 0 || mode == 1) return true;
    return party::GetRaceSettings().traffic != 0 || (G<uint8_t>(cfg + 0x10B) != 0 && R32(cfg + 0x0C) != 0);
}

bool SharedTrafficActive() {
    return IsNetworkGame() && party::Active() && party::GetOptions().shared_npcs && AllowTrafficMode();
}

bool IsGuestTrafficReceiver() { return SharedTrafficActive() && party::Snapshot().state == party::State::Joined; }

// Exact native visibility check from sub_00092D20 (TrafficDrawing::IsVisible on car + 0x10): catches EVERY
// rendered traffic car on the host, even when sound handles (+0x2C) are saturated or the car is parked/ambient.
bool IsCarActive(uint32_t car) {
    if (!car || !R32(car + kCarModelDef)) return false;
    const uint32_t drawing = car + 0x10;
    const uint32_t list = R32(drawing + 0x10);
    if (list && (R32(drawing + 0x04) != 0 || R32(drawing + 0x08) != 0 || R32(list + 0x1C) == drawing)) {
        return true;
    }
    return G<uint16_t>(car + kCarActiveHandle) != 0xFFFFu &&
           (R32(car + kCarLanePtr) != 0 || R32(car + kCarAmbientFlag) == 1 || R32(car + kCarBody) != 0);
}

bool IsLaneAcceptingTraffic(uint16_t lane_idx) {
    const uint32_t graph = R32(kRoadGraph);
    if (!graph) return false;
    const uint16_t lane_count = G<uint16_t>(graph + 0x38);
    const uint32_t lanes_base = R32(graph + 0x3C);
    if (!lanes_base || lane_idx >= lane_count) return false;
    // Verified in sub_00071F50 (0x71F65..0x71F7C): lane flags byte (+0x12) bits 0x20 and 0x02 reject traffic spawns.
    return (G<uint8_t>(lanes_base + uint32_t(lane_idx) * 20u + 0x12u) & 0x22u) == 0;
}

uint8_t FindModelIndex(uint32_t mgr, uint32_t model_def) {
    if (!mgr || !model_def) return 0xFF;
    const uint32_t table = R32(mgr + kTrafficModelTable);
    const uint16_t count = G<uint16_t>(mgr + kTrafficModelCount);
    if (!table || count == 0) return 0xFF;
    const uint16_t limit = std::min<uint16_t>(count, 255);
    for (uint16_t i = 0; i < limit; ++i) {
        if (R32(table + uint32_t(i) * 4u) == model_def) return uint8_t(i);
    }
    return 0xFF;
}

uint16_t LaneIndexOf(uint32_t lane_ptr) {
    if (!lane_ptr) return 0;
    const uint32_t graph = R32(kRoadGraph);
    const uint32_t lanes_base = graph ? R32(graph + 0x3C) : 0;
    if (!lanes_base || lane_ptr < lanes_base) return 0;
    const uint32_t diff = lane_ptr - lanes_base;
    if ((diff % 20u) != 0) return 0;
    const uint32_t idx = diff / 20u;
    return idx < 0xFFFFu ? uint16_t(idx) : 0;
}

void ResetGuestTrafficState() {
    g_guest_epoch = 0;
    g_guest_last_seq = 0;
    g_guest_has_seq = false;
    g_guest_clock_offset_s = 0.0;
    g_guest_has_clock = false;
    g_guest_last_sender_s = 0.0;
    g_guest_last_recv_s = 0.0;
    g_guest_jitter_s = 0.015;
    g_guest_tracks = {};
    g_guest_logged_synced = 0;
    g_guest_expected_cars = 0;
    g_last_good_lane = 0;
    g_has_good_lane = false;
    g_guest_spawn_fail_logs = 0;
}

void DespawnGuestCar(X86Context& ctx, uint32_t mgr, int32_t guest_slot) {
    if (!mgr || guest_slot < 0) return;
    const uint16_t max_cars = G<uint16_t>(mgr + kTrafficMaxCars);
    const uint32_t cars_base = R32(mgr + kTrafficCarsBase);
    if (!cars_base || uint32_t(guest_slot) >= uint32_t(max_cars)) return;
    const uint32_t car = cars_base + uint32_t(guest_slot) * kTrafficCarStride;
    if (!R32(car + kCarModelDef)) return;
    // Clear native despawn guards ([car+0xC4]==1, [car+0xAD]!=0, [car+0xA8]!=0) so 0x79AB0 always releases the slot.
    G<uint32_t>(car + kCarAmbientFlag) = 0;
    G<uint8_t>(car + kCarKeepAliveB) = 0;
    G<uint32_t>(car + kCarKeepAliveA) = 0;
    ThisCall(ctx, kFnDespawnCar, car, {});
}

void DespawnAllGuestTraffic(X86Context& ctx, uint32_t mgr) {
    for (auto& tr : g_guest_tracks) {
        if (tr.guest_slot >= 0) {
            DespawnGuestCar(ctx, mgr, tr.guest_slot);
            tr.guest_slot = -1;
        }
    }
}

void PushTrafficSample(GuestTrafficTrack& tr, const TrafficSample& s) {
    if (tr.count > 0) {
        const TrafficSample& prev = tr.ring[(tr.head + kTrafficHistorySize - 1) % kTrafficHistorySize];
        if (s.reset_gen != prev.reset_gen || s.model_idx != prev.model_idx || DistSq(prev.pos, s.pos) > kSnapDistSq ||
            s.sender_s < prev.sender_s) {
            tr.count = 0;
            tr.head = 0;
        }
    }
    tr.ring[tr.head] = s;
    tr.head = (tr.head + 1) % kTrafficHistorySize;
    if (tr.count < kTrafficHistorySize) ++tr.count;
    tr.active = true;
}

const TrafficSample& TrafficSampleAt(const GuestTrafficTrack& tr, unsigned oldest_idx) {
    const unsigned base = (tr.head + kTrafficHistorySize - tr.count) % kTrafficHistorySize;
    return tr.ring[(base + oldest_idx) % kTrafficHistorySize];
}

struct TrafficEval {
    Pose pose{};
    float speed = 0.0f;
};

bool EvaluateTrafficTrack(const GuestTrafficTrack& tr, double render_sender_s, TrafficEval& out) {
    if (tr.count == 0) return false;
    const TrafficSample& newest = TrafficSampleAt(tr, tr.count - 1);
    if (tr.count == 1) {
        QuatToBasis(newest.quat, out.pose);
        out.pose.pos = newest.pos;
        out.speed = newest.speed;
        return true;
    }

    if (render_sender_s <= newest.sender_s) {
        for (unsigned i = tr.count - 1; i > 0; --i) {
            const TrafficSample& a = TrafficSampleAt(tr, i - 1);
            const TrafficSample& b = TrafficSampleAt(tr, i);
            if (render_sender_s >= a.sender_s || i == 1) {
                const float dt = float(std::max(b.sender_s - a.sender_s, 1e-4));
                const float u = std::clamp(float((render_sender_s - a.sender_s) / dt), 0.0f, 1.0f);
                out.pose.pos = Hermite(a.pos, a.vel, b.pos, b.vel, dt, u);
                const Quat q = QuatSlerp(a.quat, b.quat, u);
                QuatToBasis(q, out.pose);
                out.speed = a.speed + (b.speed - a.speed) * u;
                return true;
            }
        }
    }

    // Short damped dead-reckoning for brief jitter spikes.
    const float extra = std::clamp(float(render_sender_s - newest.sender_s), 0.0f, 0.180f);
    const float damp = std::exp(-3.0f * extra);
    const float eff_dt = extra * (0.5f + 0.5f * damp);
    QuatToBasis(newest.quat, out.pose);
    for (int i = 0; i < 3; ++i) {
        out.pose.pos[size_t(i)] = newest.pos[size_t(i)] + newest.vel[size_t(i)] * eff_dt;
    }
    out.speed = newest.speed * damp;
    return true;
}

int32_t TrySpawnGuestCar(X86Context& ctx, uint32_t mgr, uint8_t host_slot, uint8_t model_idx, uint16_t lane_idx,
                         uint8_t color_packed) {
    const uint16_t model_count = G<uint16_t>(mgr + kTrafficModelCount);
    const uint16_t max_cars = G<uint16_t>(mgr + kTrafficMaxCars);
    if (!mgr || model_idx >= model_count || max_cars == 0) return -1;

    const uint32_t color_c = color_packed & 0x0Fu;
    const uint8_t color_e = uint8_t((color_packed >> 4) & 0x0Fu);

    // Build a list of guaranteed-valid road lanes (pre-filtered against 0x71F50's 0x22 mask) so parked/ambient
    // cars with lane_idx==0 never fail to spawn on the guest.
    std::vector<uint16_t> lanes;
    lanes.reserve(16);
    auto add_lane = [&](uint16_t idx) {
        if (!IsLaneAcceptingTraffic(idx)) return;
        for (uint16_t existing : lanes) {
            if (existing == idx) return;
        }
        lanes.push_back(idx);
    };
    add_lane(lane_idx);
    if (g_has_good_lane) add_lane(g_last_good_lane);
    const uint32_t graph = R32(kRoadGraph);
    const uint16_t lane_count = graph ? G<uint16_t>(graph + 0x38) : 0;
    const uint16_t scan_limit = std::min<uint16_t>(lane_count, 256);
    for (uint16_t i = 0; i < scan_limit && lanes.size() < 12; ++i) add_lane(i);
    if (lanes.empty()) lanes.push_back(lane_idx);

    // Prefer deterministic slot parity (host_slot) first, then fall back to any free car in that model's pool (-1).
    const std::array<uint32_t, 2> slot_prefs{
        (host_slot < max_cars) ? uint32_t(host_slot) : 0xFFFFFFFFu,
        0xFFFFFFFFu,
    };
    for (uint32_t pref : slot_prefs) {
        for (uint16_t candidate_lane : lanes) {
            const int32_t slot = int32_t(ThisCall(ctx, kFnSpawnTrafficCar, mgr,
                                                  {pref, uint32_t(model_idx), uint32_t(candidate_lane), 0u, color_c}));
            if (slot >= 0 && uint32_t(slot) < uint32_t(max_cars)) {
                g_last_good_lane = candidate_lane;
                g_has_good_lane = true;
                const uint32_t cars_base = R32(mgr + kTrafficCarsBase);
                if (cars_base) {
                    const uint32_t car = cars_base + uint32_t(slot) * kTrafficCarStride;
                    G<uint8_t>(car + kCarColorC) = uint8_t(color_c);
                    G<uint8_t>(car + kCarColorE) = color_e;
                }
                return slot;
            }
        }
    }
    if (g_guest_spawn_fail_logs < 8) {
        ++g_guest_spawn_fail_logs;
        LOGW("net_npcs: guest failed to spawn traffic car (host_slot=%u model=%u lane=%u)", unsigned(host_slot),
             unsigned(model_idx), unsigned(lane_idx));
    }
    return -1;
}

void SyncHostTraffic(uint32_t mgr, uint8_t city) {
    const uint16_t max_cars = G<uint16_t>(mgr + kTrafficMaxCars);
    const uint32_t cars_base = R32(mgr + kTrafficCarsBase);
    if (!cars_base || max_cars == 0) return;

    if (mgr != g_last_mgr || g_host_epoch == 0) {
        g_last_mgr = mgr;
        static uint32_t s_epoch_counter = 1;
        g_host_epoch = ++s_epoch_counter;
        g_host_prev = {};
        LOGI("net_npcs: host traffic epoch -> 0x%08X (slots=%u, models=%u, city=%u)", g_host_epoch, unsigned(max_cars),
             unsigned(G<uint16_t>(mgr + kTrafficModelCount)), unsigned(city));
    }

    const double now_s = NowSeconds();
    // Scan ALL allocated TrafficMgr slots (up to 64, e.g. 48 in San Diego) so every vehicle model pool is synced,
    // not just the lower 24 slots.
    const uint32_t slot_limit = std::min<uint32_t>(max_cars, kMaxTrafficSlots);
    const uint32_t cap = std::clamp<uint32_t>(party::GetOptions().traffic_cap, 1, kMaxTraffic);

    g_host_cars_buf.clear();
    for (uint32_t slot = 0; slot < slot_limit; ++slot) {
        const uint32_t car = cars_base + slot * kTrafficCarStride;
        if (!IsCarActive(car)) {
            if (g_host_prev[slot].valid) {
                g_host_prev[slot].valid = false;
                ++g_host_prev[slot].reset_gen;
            }
            continue;
        }
        if (g_host_cars_buf.size() >= cap) break;

        const uint8_t model_idx = FindModelIndex(mgr, R32(car + kCarModelDef));
        if (model_idx == 0xFF) continue;

        const Vec3 right = ReadVec3(car + kCarRight);
        const Vec3 up = ReadVec3(car + kCarUp);
        const Vec3 rear = ReadVec3(car + kCarRear);
        const Vec3 pos = ReadVec3(car + kCarPos);
        if (!IsFiniteVec3(right) || !IsFiniteVec3(up) || !IsFiniteVec3(rear) || !IsFiniteVec3(pos)) continue;

        float speed = GF(car + kCarSpeed);
        if (!std::isfinite(speed)) speed = 0.0f;
        const Vec3 heading = ReadVec3(car + kCarHeading);
        Vec3 vel{};
        if (IsFiniteVec3(heading)) {
            vel = {heading[0] * speed, heading[1] * speed, heading[2] * speed};
        }

        HostCarPrev& prev = g_host_prev[slot];
        if (prev.valid) {
            const double dt = now_s - prev.time_s;
            if (prev.model_idx != model_idx || DistSq(prev.pos, pos) > kSnapDistSq) {
                ++prev.reset_gen;
            } else if (dt > 0.004 && dt < 0.25) {
                const float inv_dt = float(1.0 / dt);
                Vec3 dv{(pos[0] - prev.pos[0]) * inv_dt, (pos[1] - prev.pos[1]) * inv_dt,
                        (pos[2] - prev.pos[2]) * inv_dt};
                const float v2 = dv[0] * dv[0] + dv[1] * dv[1] + dv[2] * dv[2];
                if (std::isfinite(v2) && v2 < 100.0f * 100.0f) {
                    vel = Lerp(prev.vel, dv, 0.55f);
                }
            }
        }
        prev.valid = true;
        prev.model_idx = model_idx;
        prev.time_s = now_s;
        prev.pos = pos;
        prev.vel = vel;

        const uint8_t color_c = G<uint8_t>(car + kCarColorC) & 0x0Fu;
        const uint8_t color_e = G<uint8_t>(car + kCarColorE) & 0x0Fu;
        const uint8_t color_packed = uint8_t(color_c | (color_e << 4));
        const uint8_t flags = R32(car + kCarHitPhys) != 0 ? 1u : 0u;

        g_host_cars_buf.push_back({
            .slot_idx = uint8_t(slot),
            .model_idx = model_idx,
            .color_packed = color_packed,
            .reset_gen = prev.reset_gen,
            .lane_idx = LaneIndexOf(R32(car + kCarLanePtr)),
            .flags = flags,
            .speed = speed,
            .pos = pos,
            .vel = vel,
            .quat = BasisToQuat(right, up, rear),
        });
    }

    party_npcs::PublishTraffic(g_host_epoch, city, g_host_cars_buf);
}

void SyncGuestTraffic(X86Context& ctx, uint32_t mgr, uint8_t city) {
    const uint16_t max_cars = G<uint16_t>(mgr + kTrafficMaxCars);
    const uint32_t cars_base = R32(mgr + kTrafficCarsBase);
    if (!cars_base || max_cars == 0) return;

    if (mgr != g_last_mgr) {
        g_last_mgr = mgr;
        ResetGuestTrafficState();
    }

    const double now_s = NowSeconds();
    party_npcs::DrainTrafficSnapshots(g_drain_buf);
    for (const auto& snap : g_drain_buf) {
        if (snap.city != city) continue;

        const double sender_s = double(snap.sender_ms) * 0.001;
        const double recv_s = double(snap.recv_ms) * 0.001;

        if (snap.traffic_epoch != g_guest_epoch) {
            DespawnAllGuestTraffic(ctx, mgr);
            ResetGuestTrafficState();
            g_guest_epoch = snap.traffic_epoch;
            LOGI("net_npcs: guest joined traffic epoch 0x%08X (%zu cars, city=%u)", g_guest_epoch, snap.cars.size(),
                 unsigned(city));
        }

        if (g_guest_has_seq && !SeqNewer(snap.seq, g_guest_last_seq)) continue;
        g_guest_last_seq = snap.seq;
        g_guest_has_seq = true;

        const double measured_offset = recv_s - sender_s;
        if (!g_guest_has_clock) {
            g_guest_clock_offset_s = measured_offset;
            g_guest_has_clock = true;
        } else {
            const double err = measured_offset - g_guest_clock_offset_s;
            if (std::abs(err) > 0.5) {
                g_guest_clock_offset_s = measured_offset;
            } else {
                const double alpha = (err < 0.0) ? 0.18 : 0.03;
                g_guest_clock_offset_s += err * alpha;
            }
            const double d_sender = sender_s - g_guest_last_sender_s;
            const double d_recv = recv_s - g_guest_last_recv_s;
            if (d_sender > 0.0 && d_sender < 0.5 && d_recv > 0.0 && d_recv < 0.5) {
                const double inst_jitter = std::abs(d_recv - d_sender);
                g_guest_jitter_s = g_guest_jitter_s * 0.85 + inst_jitter * 0.15;
            }
        }
        g_guest_last_sender_s = sender_s;
        g_guest_last_recv_s = recv_s;

        g_guest_expected_cars = unsigned(snap.cars.size());
        for (const auto& c : snap.cars) {
            if (c.slot_idx >= kMaxTrafficSlots) continue;
            if (c.lane_idx != 0 && IsLaneAcceptingTraffic(c.lane_idx)) {
                g_last_good_lane = c.lane_idx;
                g_has_good_lane = true;
            }
            GuestTrafficTrack& tr = g_guest_tracks[c.slot_idx];
            tr.last_seen_s = now_s;
            PushTrafficSample(tr, {
                                      .sender_s = sender_s,
                                      .pos = c.pos,
                                      .vel = c.vel,
                                      .quat = QuatNormalize(c.quat),
                                      .speed = c.speed,
                                      .model_idx = c.model_idx,
                                      .color_packed = c.color_packed,
                                      .reset_gen = c.reset_gen,
                                      .lane_idx = c.lane_idx,
                                      .flags = c.flags,
                                  });
        }
    }

    if (!g_guest_has_clock) return;

    const double delay = std::clamp(0.065 + 2.0 * g_guest_jitter_s, 0.065, 0.160);
    const double render_sender_s = (now_s - g_guest_clock_offset_s) - delay;
    const uint32_t cells = R32(kCells);

    // Pass 1: release cars that disappeared from host snapshots or changed model, freeing their model pool slots
    // before Pass 2 spawns newly appeared traffic cars.
    for (unsigned slot = 0; slot < kMaxTrafficSlots; ++slot) {
        GuestTrafficTrack& tr = g_guest_tracks[slot];
        if (!tr.active) continue;
        if (now_s - tr.last_seen_s > 0.20) {
            if (tr.guest_slot >= 0) {
                DespawnGuestCar(ctx, mgr, tr.guest_slot);
                tr.guest_slot = -1;
            }
            tr.count = 0;
            tr.head = 0;
            tr.active = false;
            continue;
        }
        if (tr.count > 0 && tr.guest_slot >= 0) {
            const TrafficSample& newest = TrafficSampleAt(tr, tr.count - 1);
            if (tr.spawned_model != newest.model_idx) {
                DespawnGuestCar(ctx, mgr, tr.guest_slot);
                tr.guest_slot = -1;
            }
        }
    }

    // Pass 2: spawn missing cars with exact model/color and smoothly update all active synced traffic poses.
    unsigned active_synced = 0;
    for (unsigned slot = 0; slot < kMaxTrafficSlots; ++slot) {
        GuestTrafficTrack& tr = g_guest_tracks[slot];
        if (!tr.active || tr.count == 0) continue;
        const TrafficSample& newest = TrafficSampleAt(tr, tr.count - 1);

        bool need_spawn = (tr.guest_slot < 0);
        if (!need_spawn && uint32_t(tr.guest_slot) < uint32_t(max_cars)) {
            const uint32_t car = cars_base + uint32_t(tr.guest_slot) * kTrafficCarStride;
            if (!IsCarActive(car)) need_spawn = true;
        }

        if (need_spawn) {
            if (tr.guest_slot >= 0) {
                DespawnGuestCar(ctx, mgr, tr.guest_slot);
                tr.guest_slot = -1;
            }
            if (now_s < tr.spawn_retry_after_s) continue;
            const int32_t spawned =
                TrySpawnGuestCar(ctx, mgr, uint8_t(slot), newest.model_idx, newest.lane_idx, newest.color_packed);
            if (spawned < 0) {
                tr.spawn_retry_after_s = now_s + 0.15;
                continue;
            }
            tr.guest_slot = spawned;
            tr.spawned_model = newest.model_idx;
            tr.spawned_color = newest.color_packed;
        }

        if (tr.guest_slot < 0 || uint32_t(tr.guest_slot) >= uint32_t(max_cars)) continue;
        const uint32_t car = cars_base + uint32_t(tr.guest_slot) * kTrafficCarStride;
        ++active_synced;

        // If the guest player just rammed this traffic car, let native hit-physics run until collision settles.
        if (R32(car + kCarHitPhys) != 0 && (newest.flags & 1u) == 0) continue;

        TrafficEval eval{};
        if (!EvaluateTrafficTrack(tr, render_sender_s, eval)) continue;

        WriteVec3(car + kCarRight, eval.pose.right);
        WriteVec3(car + kCarUp, eval.pose.up);
        WriteVec3(car + kCarRear, eval.pose.rear);
        WriteVec3(car + kCarPos, eval.pose.pos);
        WriteVec3(car + kCarLanePos, eval.pose.pos);
        WriteVec3(car + kCarHeading, {-eval.pose.rear[0], -eval.pose.rear[1], -eval.pose.rear[2]});
        G<float>(car + kCarSpeed) = eval.speed;

        if (tr.spawned_color != newest.color_packed) {
            G<uint8_t>(car + kCarColorC) = newest.color_packed & 0x0Fu;
            G<uint8_t>(car + kCarColorE) = uint8_t((newest.color_packed >> 4) & 0x0Fu);
            tr.spawned_color = newest.color_packed;
        }

        if (cells) ThisCall(ctx, kFnMoveCell, cells, {car});
        ThisCall(ctx, kFnUpdateLod, car, {});
    }

    if (active_synced > 0 && active_synced != g_guest_logged_synced &&
        (g_guest_logged_synced == 0 || std::abs(int(active_synced) - int(g_guest_logged_synced)) >= 4)) {
        g_guest_logged_synced = active_synced;
        LOGI("net_npcs: guest synced %u/%u authoritative traffic cars (epoch=0x%08X)", active_synced,
             g_guest_expected_cars, g_guest_epoch);
    }
}

}  // namespace

// Hook at 0x29C99 (on_true = 0x29CA3): enable pedestrian and traffic flags during multiplayer Cruise city init.
bool AllowMultiplayerPedestrians(X86Context& ctx, uint8_t*) {
    if (!IsNetworkGame() || !party::GetOptions().shared_npcs) return false;
    const uint32_t cfg = R32(kGameConfig);
    if (!cfg) return false;
    G<uint8_t>(cfg + 0x10A) = 1;  // ambient police / city flags
    if (AllowTrafficMode()) {
        G<uint8_t>(cfg + 0x10B) = 1;  // traffic pack + TrafficMgr creation (checked at 0x29DB2, 0x6DA35, 0x6DA6E)
    }
    G<uint8_t>(cfg + 0x10C) = 1;  // pedestrians
    G<uint8_t>(cfg + 0x10F) = 1;  // city ambient/ped area
    // Ensure the AI road graph (0x5587E0) exists before 0x6DA35 loads the city traffic pack (which reads [0x5587E0]+0x3C
    // at 0x83767). On garage return 0x29D31 skips loading it when isNetworkGame == 1 and kGameRules != 3.
    if (R32(kRoadGraph) == 0) {
        if (const uint32_t mem = CallGuest(ctx, 0x1B3B90, {0x64})) {
            ThisCall(ctx, 0x2B8B20, mem, {});
            if (const uint32_t graph = R32(kRoadGraph)) {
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
        const uint32_t cap = std::clamp<uint32_t>(party::GetOptions().traffic_cap, 4, kMaxTraffic);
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
    if (IsNetworkGame() && party::GetOptions().shared_npcs && AllowTrafficMode() && ctx.ecx) {
        if (G<uint16_t>(ctx.ecx + 0x788) == 0) {
            const uint16_t cap = uint16_t(std::clamp<uint32_t>(party::GetOptions().traffic_cap, 4, kMaxTraffic));
            G<uint16_t>(ctx.ecx + 0x788) = cap;
            LOGI("net_npcs: allocated %u shared traffic slots for multiplayer city", unsigned(cap));
        }
    }
    __imp__sub_001CDB30(ctx, base);
}

// TrafficMgr::UpdateOneCar(TrafficCar* car, float dt): thiscall, ret 8.
// On guests synced to host MCT1 traffic snapshots, skip local AI lane-driving and local distance-despawn (0x80C10)
// so host and guest never run competing simulations; keep local hit-physics (0x79BB0) and spatial cell updates.
X86_EXTERN_FUNC(__imp__sub_00080D10);
X86_FUNC(sub_00080D10) {
    if (IsGuestTrafficReceiver()) {
        const uint32_t car = R32(ctx.esp + 4);
        const uint32_t dt_bits = R32(ctx.esp + 8);
        if (car) {
            if (R32(car + kCarHitPhys) != 0) {
                ThisCall(ctx, kFnUpdateHitPhys, car, {dt_bits});
            }
            if (const uint32_t cells = R32(kCells)) {
                ThisCall(ctx, kFnMoveCell, cells, {car});
            }
        }
        Return(ctx, 0, 2);
        return;
    }
    __imp__sub_00080D10(ctx, base);
}

// Traffic manager per-frame update/spawn: thiscall(), ret 0.
X86_EXTERN_FUNC(__imp__sub_0006CC90);
X86_FUNC(sub_0006CC90) {
    const uint32_t mgr = ctx.ecx;
    if (SharedTrafficActive() && mgr) {
        const uint32_t cap = std::clamp<uint32_t>(party::GetOptions().traffic_cap, 1, kMaxTraffic);
        G<uint8_t>(mgr + kTrafficDisabled) = 0;
        G<uint32_t>(mgr + kTrafficCapNetA) = cap;
        G<uint32_t>(mgr + kTrafficCapNetB) = cap;
    }
    __imp__sub_0006CC90(ctx, base);

    if (!SharedTrafficActive() || !mgr) return;
    const uint8_t city = CurrentCity();
    if (city == party::kNoCity) return;

    const party::Room room = party::Snapshot();
    if (room.state == party::State::Hosting) {
        SyncHostTraffic(mgr, city);
    } else if (room.state == party::State::Joined) {
        SyncGuestTraffic(ctx, mgr, city);
    }
}

namespace net_npcs {

void Tick(uint32_t stage, uint32_t) {
    party_npcs::Pump();
    if (stage != kCityStage) {
        g_last_mgr = 0;
        g_host_epoch = 0;
        g_host_prev = {};
        g_host_cars_buf.clear();
        ResetGuestTrafficState();
        party_npcs::ClearTrafficState();
    }
}

void SyncPeople(X86Context&, uint32_t) {
    // Keep each peer's native pedestrian simulation running cleanly around its own car.
}

void Reset() {
    g_last_mgr = 0;
    g_host_epoch = 0;
    g_host_prev = {};
    g_host_cars_buf.clear();
    ResetGuestTrafficState();
    party_npcs::Reset();
}

}  // namespace net_npcs
