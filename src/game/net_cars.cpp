// Authoritative multiplayer vehicle synchronization:
// 1. Human players (slots 0..7): 40 Hz UDP MCV1 snapshots with adaptive jitter buffer, cubic Hermite
//    position spline, orthonormalized orientation blend, and short damped dead-reckoning (with native
//    System Link fallback smoothing when UDP 31031 is unavailable).
// 2. AI opponent bots (host -> guests):
//    - Guests suppress local AI driving/thinking/stuck-respawn by overriding sub_001E4840 (ai_mgr::Update),
//      so host and guest NEVER run fighting simulations.
//    - Host samples real transform + phInertialCS linear/angular velocity + speed + hold flags for all active
//      bots atomically at 40 Hz into a single batched MCB1 UDP packet stamped with race_epoch, wrap-safe seq,
//      and host sender_ms.
//    - Guests align sender_ms to local time via a smooth clock-offset estimator, buffer snapshots in a ring,
//      reject out-of-order/stale packets (wrap-safe), interpolate with cubic Hermite + true quaternion Slerp,
//      and apply both pose ([body + 0x10]) and real rigid-body velocity (phInertialCS::SetVelocity 0x3432B0 /
//      SetAngVelocity 0x343300), speed ([sim + 0xB0]), hold lock ([sim + 0x15C]), and wheel spin ([wheel + 0x17C]).
#include "game/net_cars.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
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
using Quat = std::array<float, 4>;  // (x, y, z, w), right-handed unit quaternion

// Verified game addresses and offsets.
constexpr uint32_t kGameConfig = 0x53F2E0;  // +0 city, +0x108 isNetworkGame, +0x3D8 local player slot
constexpr uint32_t kNetManager = 0x557EFC;  // +0x10 local net player id
constexpr uint32_t kPlayerRoot = 0x558814;  // +0x28 player count, 0x2BD910 GetPlayer(i)
constexpr uint32_t kAiManager = 0x534074;   // +0 count, +8 AI array (stride 0x43C, racer at +0xC)
constexpr uint32_t kAiStride = 0x43C;
constexpr uint32_t kAiRacerOff = 0x0C;
constexpr uint32_t kCityStage = 2;

// Player / vehicle / physics offsets (verified in 0x2C0540, 0x2C1812, 0x2A35A0, 0x330500, 0x3432B0, 0x343300).
constexpr uint32_t kPlayerSlot = 0x5C;
constexpr uint32_t kPlayerNetPose = 0x90;  // 7 floats packed by 0x8B970 (quat + pos)
constexpr uint32_t kPlayerNetVel = 0xAC;   // 3 floats (linear velocity)
constexpr uint32_t kPlayerNetValid = 0xBC;
constexpr uint32_t kRacerCar = 0x14;
constexpr uint32_t kCarSim = 0x08;
constexpr uint32_t kCarSelf = 0x1C;
constexpr uint32_t kSelfMatrix = 0x10;  // right(+0x10), up(+0x1C), rear(+0x28), pos(+0x34)
constexpr uint32_t kSimCollider = 0x68;
constexpr uint32_t kSimSpeed = 0xB0;
constexpr uint32_t kSimWheels = 0xD8;
constexpr uint32_t kSimHoldFlags = 0x15C;
constexpr uint32_t kColliderBody = 0x04;
constexpr uint32_t kColliderIcs = 0x10;
constexpr uint32_t kIcsLinVel = 0x44;  // phInertialCS linear velocity (Vec3)
constexpr uint32_t kIcsAngVel = 0x50;  // phInertialCS angular velocity (Vec3)
constexpr uint32_t kWheelRadius = 0x100;
constexpr uint32_t kWheelSpin = 0x17C;

constexpr uint32_t kFnIsLocalPlayer = 0x269470;   // cdecl(slot), ret 0 (1 if local controller)
constexpr uint32_t kFnGetPlayer = 0x2BD910;       // thiscall(i) on [0x558814], ret 4
constexpr uint32_t kFnPackMatrix34 = 0x8B970;     // thiscall(const Matrix34*) on player+0x90, ret 4
constexpr uint32_t kFnColliderSetMat = 0x2A35A0;  // thiscall(const Matrix34*) on phCollider, ret 4
constexpr uint32_t kFnSetHoldFlags = 0x120EE0;    // thiscall(flags) on sim, ret 4
constexpr uint32_t kFnIcsSetLinVel = 0x3432B0;    // thiscall(const Vec3*) on phInertialCS, ret 4
constexpr uint32_t kFnIcsSetAngVel = 0x343300;    // thiscall(const Vec3*) on phInertialCS, ret 4

constexpr unsigned kMaxPlayers = 8;
constexpr unsigned kMaxBots = party_npcs::kMaxBots;
constexpr unsigned kHistorySize = 8;
constexpr unsigned kBotHistorySize = 16;
constexpr float kSnapDistSq = 15.0f * 15.0f;
constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 2.0f * kPi;

// Scoped guest stack allocation for passing Vec3 pointers to native physics setters.
class GuestVec3 {
public:
    GuestVec3(X86Context& ctx, const Vec3& v) : ctx_(ctx), esp_(ctx.esp) {
        ctx.esp -= 16;
        addr_ = ctx.esp;
        G<float>(addr_) = v[0];
        G<float>(addr_ + 4) = v[1];
        G<float>(addr_ + 8) = v[2];
    }
    ~GuestVec3() { ctx_.esp = esp_; }
    GuestVec3(const GuestVec3&) = delete;
    GuestVec3& operator=(const GuestVec3&) = delete;
    uint32_t Address() const { return addr_; }

private:
    X86Context& ctx_;
    uint32_t esp_;
    uint32_t addr_;
};

struct Pose {
    Vec3 right{1, 0, 0};
    Vec3 up{0, 1, 0};
    Vec3 forward{0, 0, 1};
    Vec3 pos{};
};

// Scoped guest stack allocation for passing a Matrix34 (48 bytes) to native helpers (0x2A35A0, 0x8B970).
class GuestMatrix34 {
public:
    GuestMatrix34(X86Context& ctx, const Pose& p) : ctx_(ctx), esp_(ctx.esp) {
        ctx.esp -= 48;
        addr_ = ctx.esp;
        for (int i = 0; i < 3; ++i) {
            G<float>(addr_ + uint32_t(i * 4)) = p.right[size_t(i)];
            G<float>(addr_ + 12 + uint32_t(i * 4)) = p.up[size_t(i)];
            G<float>(addr_ + 24 + uint32_t(i * 4)) = p.forward[size_t(i)];
            G<float>(addr_ + 36 + uint32_t(i * 4)) = p.pos[size_t(i)];
        }
    }
    ~GuestMatrix34() { ctx_.esp = esp_; }
    GuestMatrix34(const GuestMatrix34&) = delete;
    GuestMatrix34& operator=(const GuestMatrix34&) = delete;
    uint32_t Address() const { return addr_; }

private:
    X86Context& ctx_;
    uint32_t esp_;
    uint32_t addr_;
};

struct BufferedSample {
    double time_s = 0.0;
    Vec3 pos{};
    Vec3 vel{};
    Vec3 right{1, 0, 0};
    Vec3 up{0, 1, 0};
    Vec3 forward{0, 0, 1};
};

struct RemoteTrack {
    std::array<BufferedSample, kHistorySize> ring{};
    unsigned count = 0;
    unsigned head = 0;
    uint16_t last_udp_seq = 0;
    bool has_seq = false;
    double clock_offset_s = 0.0;
    bool has_clock = false;
    double last_sender_s = 0.0;
    double last_recv_s = 0.0;
    double jitter_s = 0.015;
};

struct BotSample {
    double sender_s = 0.0;
    Vec3 pos{};
    Vec3 vel{};
    Vec3 ang_vel{};
    Quat quat{0, 0, 0, 1};
    float speed = 0.0f;
    uint8_t flags = 0;
    uint8_t reset_gen = 0;
};

struct BotTrack {
    std::array<BotSample, kBotHistorySize> ring{};
    unsigned count = 0;
    unsigned head = 0;
    bool has_sample = false;
    uint8_t last_reset_gen = 0;
    float last_spin = 0.0f;
};

struct BotHostPrev {
    bool valid = false;
    Vec3 pos{};
    uint8_t reset_gen = 0;
};

struct BotEval {
    Pose pose{};
    Vec3 vel{};
    Vec3 ang_vel{};
    float speed = 0.0f;
    uint8_t flags = 0;
};

// Human player state.
std::array<RemoteTrack, kMaxPlayers> g_player_tracks{};
Vec3 g_local_prev_pos{};
Vec3 g_local_vel{};
double g_local_prev_s = 0.0;
bool g_has_local_prev = false;
unsigned g_diag_count = 0;

// Authoritative AI bot state (host).
uint32_t g_host_epoch = 0;
uint32_t g_host_last_ai_mgr = 0;
uint32_t g_host_last_ai_count = 0;
std::array<BotHostPrev, kMaxBots> g_host_bot_prev{};
std::vector<party_npcs::BotState> g_host_bots_buf;

// Authoritative AI bot state (guest).
uint32_t g_guest_epoch = 0;
uint16_t g_guest_last_seq = 0;
bool g_guest_has_seq = false;
double g_guest_clock_offset_s = 0.0;  // local_s - sender_s
bool g_guest_has_clock = false;
double g_guest_last_sender_s = 0.0;
double g_guest_last_recv_s = 0.0;
double g_guest_jitter_s = 0.015;
double g_guest_last_frame_s = 0.0;
std::array<BotTrack, kMaxBots> g_guest_bot_tracks{};
std::vector<party_npcs::BotSnapshot> g_drain_buf;

double NowSeconds() {
    using namespace std::chrono;
    return duration<double>(Clock::now().time_since_epoch()).count();
}

uint32_t NextEpoch() {
    static uint32_t seed =
        uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count());
    ++seed;
    return seed ? seed : ++seed;
}

bool SeqNewer(uint16_t s, uint16_t prev) { return int16_t(s - prev) > 0; }

bool IsNetworkGame() {
    const uint32_t cfg = R32(kGameConfig);
    return cfg && G<uint8_t>(cfg + 0x108) != 0;
}

uint8_t CurrentCity() {
    const uint32_t cfg = R32(kGameConfig);
    return cfg ? uint8_t(R32(cfg)) : party::kNoCity;
}

bool IsFiniteVec3(const Vec3& v) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }

bool IsFiniteQuat(const Quat& q) {
    return std::isfinite(q[0]) && std::isfinite(q[1]) && std::isfinite(q[2]) && std::isfinite(q[3]);
}

float DistSq(const Vec3& a, const Vec3& b) {
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return dx * dx + dy * dy + dz * dz;
}

float Dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

Vec3 Normalize(const Vec3& v, const Vec3& fallback) {
    const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (len < 1e-4f || !std::isfinite(len)) return fallback;
    return {v[0] / len, v[1] / len, v[2] / len};
}

Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

Vec3 Lerp(const Vec3& a, const Vec3& b, float t) {
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
}

Quat QuatNormalize(const Quat& q) {
    const float len = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (len < 1e-6f || !std::isfinite(len)) return {0.0f, 0.0f, 0.0f, 1.0f};
    const float inv = 1.0f / len;
    return {q[0] * inv, q[1] * inv, q[2] * inv, q[3] * inv};
}

// Convert orthonormal basis (columns: right, up, forward) to unit quaternion (x, y, z, w) using Shepperd's method.
Quat BasisToQuat(const Vec3& right_in, const Vec3& up_in, const Vec3& fwd_in) {
    const Vec3 fwd = Normalize(fwd_in, {0, 0, 1});
    const Vec3 right = Normalize(Cross(up_in, fwd), right_in);
    const Vec3 up = Normalize(Cross(fwd, right), {0, 1, 0});

    const float m00 = right[0], m01 = up[0], m02 = fwd[0];
    const float m10 = right[1], m11 = up[1], m12 = fwd[1];
    const float m20 = right[2], m21 = up[2], m22 = fwd[2];
    const float trace = m00 + m11 + m22;

    Quat q{};
    if (trace > 0.0f) {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q = {(m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, 0.25f * s};
    } else if (m00 > m11 && m00 > m22) {
        const float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        q = {0.25f * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s};
    } else if (m11 > m22) {
        const float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        q = {(m01 + m10) / s, 0.25f * s, (m12 + m21) / s, (m02 - m20) / s};
    } else {
        const float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        q = {(m02 + m20) / s, (m12 + m21) / s, 0.25f * s, (m10 - m01) / s};
    }
    return QuatNormalize(q);
}

void QuatToBasis(const Quat& q_in, Pose& out) {
    const Quat q = QuatNormalize(q_in);
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    const float xx = x * x, yy = y * y, zz = z * z;
    const float xy = x * y, xz = x * z, yz = y * z;
    const float wx = w * x, wy = w * y, wz = w * z;

    out.right = {1.0f - 2.0f * (yy + zz), 2.0f * (xy + wz), 2.0f * (xz - wy)};
    out.up = {2.0f * (xy - wz), 1.0f - 2.0f * (xx + zz), 2.0f * (yz + wx)};
    out.forward = {2.0f * (xz + wy), 2.0f * (yz - wx), 1.0f - 2.0f * (xx + yy)};
}

// Shortest-arc spherical linear interpolation between unit quaternions.
Quat QuatSlerp(const Quat& a, Quat b, float t) {
    float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    if (dot < 0.0f) {
        dot = -dot;
        for (int i = 0; i < 4; ++i) b[size_t(i)] = -b[size_t(i)];
    }
    if (dot > 0.9995f) {
        return QuatNormalize(
            {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t, a[3] + (b[3] - a[3]) * t});
    }
    const float theta = std::acos(std::clamp(dot, -1.0f, 1.0f));
    const float sin_t = std::sin(theta);
    const float wa = std::sin((1.0f - t) * theta) / sin_t;
    const float wb = std::sin(t * theta) / sin_t;
    return QuatNormalize({wa * a[0] + wb * b[0], wa * a[1] + wb * b[1], wa * a[2] + wb * b[2], wa * a[3] + wb * b[3]});
}

// Integrate world-space angular velocity omega over dt onto orientation quaternion q (dq/dt = 0.5 * omega * q).
Quat QuatIntegrate(const Quat& q, const Vec3& omega, float dt) {
    const float wx = omega[0], wy = omega[1], wz = omega[2];
    const float speed = std::sqrt(wx * wx + wy * wy + wz * wz);
    if (speed < 1e-4f || dt <= 0.0f || !std::isfinite(speed)) return q;
    const float half_angle = 0.5f * std::min(speed * dt, 0.5f);
    const float s = std::sin(half_angle) / speed;
    const Quat dq{wx * s, wy * s, wz * s, std::cos(half_angle)};
    const Quat r{
        dq[3] * q[0] + dq[0] * q[3] + dq[1] * q[2] - dq[2] * q[1],
        dq[3] * q[1] - dq[0] * q[2] + dq[1] * q[3] + dq[2] * q[0],
        dq[3] * q[2] + dq[0] * q[1] - dq[1] * q[0] + dq[2] * q[3],
        dq[3] * q[3] - dq[0] * q[0] - dq[1] * q[1] - dq[2] * q[2],
    };
    return QuatNormalize(r);
}

// Orthonormalized orientation blend between two car 3x3 frames (preserves exact unit scale and orthogonality).
void BlendBasis(const Vec3& up0, const Vec3& fwd0, const Vec3& up1, const Vec3& fwd1, float t, Pose& out) {
    out.forward = Normalize(Lerp(fwd0, fwd1, t), fwd1);
    const Vec3 up_raw = Normalize(Lerp(up0, up1, t), up1);
    out.right = Normalize(Cross(up_raw, out.forward), {1, 0, 0});
    out.up = Normalize(Cross(out.forward, out.right), {0, 1, 0});
}

// Cubic Hermite spline using both position and velocity at endpoints for natural cornering arcs.
Vec3 Hermite(const Vec3& p0, const Vec3& v0, const Vec3& p1, const Vec3& v1, float dt, float u) {
    const float u2 = u * u;
    const float u3 = u2 * u;
    const float h00 = 2.0f * u3 - 3.0f * u2 + 1.0f;
    const float h10 = u3 - 2.0f * u2 + u;
    const float h01 = -2.0f * u3 + 3.0f * u2;
    const float h11 = u3 - u2;
    Vec3 r{};
    for (int i = 0; i < 3; ++i) {
        r[size_t(i)] = h00 * p0[size_t(i)] + h10 * dt * v0[size_t(i)] + h01 * p1[size_t(i)] + h11 * dt * v1[size_t(i)];
    }
    return r;
}

Vec3 ReadVec3(uint32_t va) { return {G<float>(va), G<float>(va + 4), G<float>(va + 8)}; }

bool ReadPose(uint32_t mat_va, Pose& out) {
    out.right = ReadVec3(mat_va);
    out.up = ReadVec3(mat_va + 12);
    out.forward = ReadVec3(mat_va + 24);
    out.pos = ReadVec3(mat_va + 36);
    return IsFiniteVec3(out.pos) && IsFiniteVec3(out.right) && IsFiniteVec3(out.up) && IsFiniteVec3(out.forward);
}

void WritePose(uint32_t mat_va, const Pose& p) {
    for (int i = 0; i < 3; ++i) {
        G<float>(mat_va + uint32_t(i * 4)) = p.right[size_t(i)];
        G<float>(mat_va + 12 + uint32_t(i * 4)) = p.up[size_t(i)];
        G<float>(mat_va + 24 + uint32_t(i * 4)) = p.forward[size_t(i)];
        G<float>(mat_va + 36 + uint32_t(i * 4)) = p.pos[size_t(i)];
    }
}

uint32_t IcsOfSim(uint32_t sim) {
    const uint32_t collider = sim ? R32(sim + kSimCollider) : 0;
    const uint32_t ics = collider ? R32(collider + kColliderIcs) : 0;
    return (ics && R32(ics)) ? ics : 0;
}

void PushPlayerSample(RemoteTrack& tr, const BufferedSample& s) {
    if (tr.count > 0) {
        const BufferedSample& prev = tr.ring[(tr.head + kHistorySize - 1) % kHistorySize];
        if (DistSq(prev.pos, s.pos) > kSnapDistSq) {
            tr.count = 0;
            tr.head = 0;
        }
    }
    tr.ring[tr.head] = s;
    tr.head = (tr.head + 1) % kHistorySize;
    if (tr.count < kHistorySize) ++tr.count;
}

const BufferedSample& PlayerSampleAt(const RemoteTrack& tr, unsigned oldest_idx) {
    const unsigned base = (tr.head + kHistorySize - tr.count) % kHistorySize;
    return tr.ring[(base + oldest_idx) % kHistorySize];
}

bool EvaluatePlayerTrack(const RemoteTrack& tr, double now_s, Pose& out, Vec3& out_vel) {
    if (tr.count == 0 || !tr.has_clock) return false;
    const BufferedSample& newest = PlayerSampleAt(tr, tr.count - 1);
    if (tr.count == 1) {
        out = {newest.right, newest.up, newest.forward, newest.pos};
        out_vel = newest.vel;
        return true;
    }

    // Align render time to the sender's clock so VPN packet bursts never collapse Hermite dt.
    const double delay = std::clamp(0.055 + 2.0 * tr.jitter_s, 0.055, 0.140);
    const double render_t = (now_s - tr.clock_offset_s) - delay;
    if (render_t <= newest.time_s) {
        for (unsigned i = tr.count - 1; i > 0; --i) {
            const BufferedSample& a = PlayerSampleAt(tr, i - 1);
            const BufferedSample& b = PlayerSampleAt(tr, i);
            if (render_t >= a.time_s || i == 1) {
                const float dt = float(std::max(b.time_s - a.time_s, 1e-4));
                const float u = std::clamp(float((render_t - a.time_s) / dt), 0.0f, 1.0f);
                out.pos = Hermite(a.pos, a.vel, b.pos, b.vel, dt, u);
                BlendBasis(a.up, a.forward, b.up, b.forward, u, out);
                out_vel = Lerp(a.vel, b.vel, u);
                return true;
            }
        }
    }

    const float extra = std::clamp(float(render_t - newest.time_s), 0.0f, 0.160f);
    const float damp = std::exp(-3.5f * extra);
    const float eff_dt = extra * (0.5f + 0.5f * damp);
    out.right = newest.right;
    out.up = newest.up;
    out.forward = newest.forward;
    for (int i = 0; i < 3; ++i) {
        out.pos[size_t(i)] = newest.pos[size_t(i)] + newest.vel[size_t(i)] * eff_dt;
        out_vel[size_t(i)] = newest.vel[size_t(i)] * damp;
    }
    return true;
}

void ResetBotGuestState() {
    g_guest_epoch = 0;
    g_guest_last_seq = 0;
    g_guest_has_seq = false;
    g_guest_clock_offset_s = 0.0;
    g_guest_has_clock = false;
    g_guest_last_sender_s = 0.0;
    g_guest_last_recv_s = 0.0;
    g_guest_jitter_s = 0.015;
    g_guest_bot_tracks = {};
}

void PushBotSample(BotTrack& tr, const BotSample& s) {
    if (tr.count > 0) {
        const BotSample& prev = tr.ring[(tr.head + kBotHistorySize - 1) % kBotHistorySize];
        if (s.reset_gen != prev.reset_gen || DistSq(prev.pos, s.pos) > kSnapDistSq || s.sender_s < prev.sender_s) {
            tr.count = 0;
            tr.head = 0;
        }
    }
    tr.ring[tr.head] = s;
    tr.head = (tr.head + 1) % kBotHistorySize;
    if (tr.count < kBotHistorySize) ++tr.count;
    tr.has_sample = true;
    tr.last_reset_gen = s.reset_gen;
}

const BotSample& BotSampleAt(const BotTrack& tr, unsigned oldest_idx) {
    const unsigned base = (tr.head + kBotHistorySize - tr.count) % kBotHistorySize;
    return tr.ring[(base + oldest_idx) % kBotHistorySize];
}

bool EvaluateBotTrack(const BotTrack& tr, double render_sender_s, BotEval& out) {
    if (tr.count == 0) return false;
    const BotSample& newest = BotSampleAt(tr, tr.count - 1);
    if (tr.count == 1) {
        QuatToBasis(newest.quat, out.pose);
        out.pose.pos = newest.pos;
        out.vel = newest.vel;
        out.ang_vel = newest.ang_vel;
        out.speed = newest.speed;
        out.flags = newest.flags;
        return true;
    }

    if (render_sender_s <= newest.sender_s) {
        for (unsigned i = tr.count - 1; i > 0; --i) {
            const BotSample& a = BotSampleAt(tr, i - 1);
            const BotSample& b = BotSampleAt(tr, i);
            if (render_sender_s >= a.sender_s || i == 1) {
                const float dt = float(std::max(b.sender_s - a.sender_s, 1e-4));
                const float u = std::clamp(float((render_sender_s - a.sender_s) / dt), 0.0f, 1.0f);
                out.pose.pos = Hermite(a.pos, a.vel, b.pos, b.vel, dt, u);
                const Quat q = QuatSlerp(a.quat, b.quat, u);
                QuatToBasis(q, out.pose);
                out.vel = Lerp(a.vel, b.vel, u);
                out.ang_vel = Lerp(a.ang_vel, b.ang_vel, u);
                out.speed = a.speed + (b.speed - a.speed) * u;
                out.flags = u >= 0.5f ? b.flags : a.flags;
                return true;
            }
        }
    }

    // Short damped dead-reckoning (position + angular velocity) for brief VPN/Wi-Fi jitter spikes.
    const float extra = std::clamp(float(render_sender_s - newest.sender_s), 0.0f, 0.200f);
    const float damp = std::exp(-3.0f * extra);
    const float eff_dt = extra * (0.5f + 0.5f * damp);
    const Quat q = QuatIntegrate(newest.quat, newest.ang_vel, eff_dt);
    QuatToBasis(q, out.pose);
    for (int i = 0; i < 3; ++i) {
        out.pose.pos[size_t(i)] = newest.pos[size_t(i)] + newest.vel[size_t(i)] * eff_dt;
        out.vel[size_t(i)] = newest.vel[size_t(i)] * damp;
        out.ang_vel[size_t(i)] = newest.ang_vel[size_t(i)] * damp;
    }
    out.speed = newest.speed * damp;
    out.flags = newest.flags;
    return true;
}

void SyncHostBots(uint32_t ai_mgr, uint32_t ai_count, uint32_t ai_base, uint8_t city) {
    if (ai_mgr != g_host_last_ai_mgr || ai_count != g_host_last_ai_count) {
        g_host_last_ai_mgr = ai_mgr;
        g_host_last_ai_count = ai_count;
        g_host_epoch = NextEpoch();
        g_host_bot_prev = {};
        const uint32_t cfg = R32(kGameConfig);
        LOGI("net_cars: host AI race epoch -> 0x%08X (%u bots, active=%u, mode=%u, city=%u)", g_host_epoch, ai_count,
             R32(ai_mgr + 4), cfg ? R32(cfg + 0x18) : 99u, unsigned(city));
    }

    g_host_bots_buf.clear();
    for (uint32_t i = 0; i < ai_count; ++i) {
        const uint32_t racer = ai_base + i * kAiStride + kAiRacerOff;
        const uint32_t car = R32(racer + kRacerCar);
        const uint32_t sim = car ? R32(car + kCarSim) : 0;
        const uint32_t body = car ? R32(car + kCarSelf) : 0;
        if (!body) continue;

        Pose cur{};
        if (!ReadPose(body + kSelfMatrix, cur)) continue;

        Vec3 vel{};
        Vec3 ang_vel{};
        float speed = 0.0f;
        uint8_t flags = 0;
        if (sim) {
            if (const uint32_t ics = IcsOfSim(sim)) {
                const Vec3 v = ReadVec3(ics + kIcsLinVel);
                const Vec3 av = ReadVec3(ics + kIcsAngVel);
                if (IsFiniteVec3(v)) vel = v;
                if (IsFiniteVec3(av)) ang_vel = av;
            }
            const float spd = G<float>(sim + kSimSpeed);
            if (std::isfinite(spd)) speed = spd;
            if (R32(sim + kSimHoldFlags) & 1u) flags |= 1u;
        }

        BotHostPrev& prev = g_host_bot_prev[i];
        if (prev.valid && DistSq(prev.pos, cur.pos) > kSnapDistSq) {
            ++prev.reset_gen;
        }
        prev.pos = cur.pos;
        prev.valid = true;

        g_host_bots_buf.push_back({
            .bot_index = uint8_t(i),
            .flags = flags,
            .reset_gen = prev.reset_gen,
            .speed = speed,
            .pos = cur.pos,
            .vel = vel,
            .ang_vel = ang_vel,
            .quat = BasisToQuat(cur.right, cur.up, cur.forward),
        });
    }

    party_npcs::PublishBots(g_host_epoch, city, g_host_bots_buf);
}

void IngestGuestBotSnapshots(uint8_t city) {
    party_npcs::DrainBotSnapshots(g_drain_buf);
    for (const auto& snap : g_drain_buf) {
        if (snap.city != city) continue;

        const double sender_s = double(snap.sender_ms) * 0.001;
        const double recv_s = double(snap.recv_ms) * 0.001;

        if (snap.race_epoch != g_guest_epoch) {
            ResetBotGuestState();
            g_guest_epoch = snap.race_epoch;
            LOGI("net_cars: guest joined AI race epoch 0x%08X (%zu bots, city=%u)", g_guest_epoch, snap.bots.size(),
                 unsigned(city));
        }

        if (g_guest_has_seq && !SeqNewer(snap.seq, g_guest_last_seq)) continue;
        g_guest_last_seq = snap.seq;
        g_guest_has_seq = true;

        // Smooth sender-to-local clock offset (fast down-track on lower latency, slow up-track against spikes).
        const double measured_offset = recv_s - sender_s;
        if (!g_guest_has_clock) {
            g_guest_clock_offset_s = measured_offset;
            g_guest_has_clock = true;
        } else {
            const double alpha = (measured_offset < g_guest_clock_offset_s) ? 0.15 : 0.02;
            g_guest_clock_offset_s += (measured_offset - g_guest_clock_offset_s) * alpha;

            const double arr_dt = recv_s - g_guest_last_recv_s;
            const double snd_dt = sender_s - g_guest_last_sender_s;
            if (snd_dt > 0.0 && snd_dt < 0.5) {
                const double diff = std::abs(arr_dt - snd_dt);
                g_guest_jitter_s += (std::min(diff, 0.10) - g_guest_jitter_s) * 0.15;
            }
        }
        g_guest_last_sender_s = sender_s;
        g_guest_last_recv_s = recv_s;

        for (const auto& b : snap.bots) {
            if (b.bot_index >= kMaxBots) continue;
            if (!IsFiniteVec3(b.pos) || !IsFiniteVec3(b.vel) || !IsFiniteVec3(b.ang_vel) || !IsFiniteQuat(b.quat)) {
                continue;
            }
            PushBotSample(g_guest_bot_tracks[b.bot_index], {
                                                               .sender_s = sender_s,
                                                               .pos = b.pos,
                                                               .vel = b.vel,
                                                               .ang_vel = b.ang_vel,
                                                               .quat = QuatNormalize(b.quat),
                                                               .speed = std::isfinite(b.speed) ? b.speed : 0.0f,
                                                               .flags = b.flags,
                                                               .reset_gen = b.reset_gen,
                                                           });
        }
    }
}

void ApplyGuestBots(X86Context& ctx, uint32_t ai_count, uint32_t ai_base, uint8_t city, double now_s) {
    IngestGuestBotSnapshots(city);
    if (!g_guest_has_clock) return;

    float frame_dt = 0.0f;
    if (g_guest_last_frame_s > 0.0) {
        frame_dt = std::clamp(float(now_s - g_guest_last_frame_s), 0.0f, 0.05f);
    }
    g_guest_last_frame_s = now_s;

    const double playout_delay_s = std::clamp(0.055 + 2.0 * g_guest_jitter_s, 0.055, 0.140);
    const double render_sender_s = (now_s - g_guest_clock_offset_s) - playout_delay_s;

    for (uint32_t i = 0; i < ai_count; ++i) {
        BotTrack& tr = g_guest_bot_tracks[i];
        BotEval eval{};
        if (!EvaluateBotTrack(tr, render_sender_s, eval)) continue;

        const uint32_t racer = ai_base + i * kAiStride + kAiRacerOff;
        const uint32_t car = R32(racer + kRacerCar);
        const uint32_t sim = car ? R32(car + kCarSim) : 0;
        const uint32_t body = car ? R32(car + kCarSelf) : 0;
        if (!body) continue;

        const uint32_t collider = sim ? R32(sim + kSimCollider) : 0;
        if (collider && R32(collider + kColliderBody) == body && R32(collider)) {
            // Use phCollider::SetMatrix (0x2A35A0) so the collider broadphase/bounds stay synced with [body + 0x10].
            GuestMatrix34 gm(ctx, eval.pose);
            ThisCall(ctx, kFnColliderSetMat, collider, {gm.Address()});
        } else {
            WritePose(body + kSelfMatrix, eval.pose);
        }

        if (!sim) continue;
        // Write authoritative linear/angular velocities into phInertialCS so collisions, momentum,
        // engine audio, and tire smoke follow the host's real physics state.
        if (const uint32_t ics = IcsOfSim(sim)) {
            {
                GuestVec3 lv(ctx, eval.vel);
                ThisCall(ctx, kFnIcsSetLinVel, ics, {lv.Address()});
            }
            {
                GuestVec3 av(ctx, eval.ang_vel);
                ThisCall(ctx, kFnIcsSetAngVel, ics, {av.Address()});
            }
        }
        G<float>(sim + kSimSpeed) = eval.speed;

        // Mirror countdown/start-line hold flag without stomping other physics flags.
        const uint32_t cur_hold = R32(sim + kSimHoldFlags);
        if (eval.flags & 1u) {
            if (!(cur_hold & 1u)) ThisCall(ctx, kFnSetHoldFlags, sim, {1});
        } else if (cur_hold == 1u) {
            ThisCall(ctx, kFnSetHoldFlags, sim, {0});
        }

        // Spin guest bot wheels smoothly from projected forward speed (MC3 row 2 points rearward).
        if (frame_dt > 0.0f) {
            const float fwd_speed = -Dot(eval.vel, eval.pose.forward);
            for (uint32_t w = 0; w < 4; ++w) {
                const uint32_t wheel = R32(sim + kSimWheels + w * 4);
                if (!wheel) continue;
                const float radius = G<float>(wheel + kWheelRadius);
                if (radius <= 0.1f || radius >= 1.5f) continue;
                float spin = G<float>(wheel + kWheelSpin) + (fwd_speed / radius) * frame_dt;
                if (std::isfinite(spin)) {
                    spin = std::fmod(spin, kTwoPi);
                    G<float>(wheel + kWheelSpin) = spin;
                }
            }
        }
    }
}

void SyncHumanPlayers(X86Context& ctx, double now_s) {
    const uint32_t root = R32(kPlayerRoot);
    const uint32_t cfg = R32(kGameConfig);
    if (!root || !cfg) return;

    const uint32_t count = std::min<uint32_t>(R32(root + 0x28), kMaxPlayers);
    const uint32_t local_slot = R32(cfg + 0x3D8);
    const uint32_t net_mgr = R32(kNetManager);
    const uint32_t net_local = net_mgr ? R32(net_mgr + 0x10) : 0xFFFFFFFFu;
    if (net_local != 0xFFFFFFFFu && net_local != local_slot && g_diag_count < 10) {
        ++g_diag_count;
        LOGR("net_cars: slot mismatch cfg+0x3D8=%u net_mgr+0x10=%u", local_slot, net_local);
    }

    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t p = ThisCall(ctx, kFnGetPlayer, root, {i});
        const uint32_t car = p ? R32(p + kRacerCar) : 0;
        const uint32_t sim = car ? R32(car + kCarSim) : 0;
        const uint32_t body = car ? R32(car + kCarSelf) : 0;
        if (!body) continue;
        const uint32_t mat_va = body + kSelfMatrix;

        Pose cur{};
        if (!ReadPose(mat_va, cur)) continue;

        const uint32_t p_slot = R32(p + kPlayerSlot);
        const bool is_local = (p_slot == local_slot) || (CallGuest(ctx, kFnIsLocalPlayer, {p_slot}) & 0xFF) != 0;
        if (is_local) {
            // Read real physics linear velocity from phInertialCS (same as native 0x2C1856) instead of finite diff.
            Vec3 vel{};
            if (const uint32_t ics = IcsOfSim(sim)) {
                const Vec3 v = ReadVec3(ics + kIcsLinVel);
                if (IsFiniteVec3(v) && DistSq(v, {0, 0, 0}) < 140.0f * 140.0f) vel = v;
            }
            if (g_has_local_prev) {
                const float dt = float(now_s - g_local_prev_s);
                const float dy = cur.pos[1] - g_local_prev_pos[1];
                if (dt > 0.002f && dt < 0.25f && dy < -1.5f && g_diag_count < 10) {
                    ++g_diag_count;
                    LOGR("net_cars: local car vertical drop dy=%.2f (y %.2f -> %.2f, dt=%.3f s, slot=%u, vel=%.1f)", dy,
                         g_local_prev_pos[1], cur.pos[1], dt, p_slot, vel[1]);
                }
            }
            g_local_prev_pos = cur.pos;
            g_local_vel = vel;
            g_local_prev_s = now_s;
            g_has_local_prev = true;
            party_npcs::PublishLocalCar(uint8_t(p_slot < kMaxPlayers ? p_slot : i), cur.pos, g_local_vel, cur.right,
                                        cur.up, cur.forward);
            continue;
        }

        const unsigned track_idx = p_slot < kMaxPlayers ? p_slot : i;
        RemoteTrack& tr = g_player_tracks[track_idx];

        // Feed fresh 40 Hz MCV1 updates into MC3's native remote-player target ([player+0x90], [player+0xAC],
        // [player+0xBC]) instead of overwriting [body+0x10] raw and fighting sub_002C0540's spring-damper physics.
        party_npcs::CarSample udp{};
        if (!party_npcs::LatestRemoteCar(uint8_t(track_idx), udp)) continue;
        if (!IsFiniteVec3(udp.pos) || !IsFiniteVec3(udp.vel) || !IsFiniteVec3(udp.right) || !IsFiniteVec3(udp.up) ||
            !IsFiniteVec3(udp.forward)) {
            continue;
        }

        if (!tr.has_seq || SeqNewer(udp.seq, tr.last_udp_seq)) {
            const double sender_s = double(udp.sender_ms) * 0.001;
            const double recv_s = double(udp.recv_ms) * 0.001;
            const double measured_offset = recv_s - sender_s;
            if (!tr.has_clock) {
                tr.clock_offset_s = measured_offset;
                tr.has_clock = true;
            } else {
                const double alpha = (measured_offset < tr.clock_offset_s) ? 0.15 : 0.02;
                tr.clock_offset_s += (measured_offset - tr.clock_offset_s) * alpha;
                const double arr_dt = recv_s - tr.last_recv_s;
                const double snd_dt = sender_s - tr.last_sender_s;
                if (snd_dt > 0.0 && snd_dt < 0.5) {
                    const double diff = std::abs(arr_dt - snd_dt);
                    tr.jitter_s += (std::min(diff, 0.10) - tr.jitter_s) * 0.15;
                }
            }
            tr.last_udp_seq = udp.seq;
            tr.has_seq = true;
            tr.last_sender_s = sender_s;
            tr.last_recv_s = recv_s;
            PushPlayerSample(tr, {sender_s, udp.pos, udp.vel, udp.right, udp.up, udp.forward});
        }

        Pose target{};
        Vec3 target_vel{};
        if (EvaluatePlayerTrack(tr, now_s, target, target_vel)) {
            GuestMatrix34 gm(ctx, target);
            ThisCall(ctx, kFnPackMatrix34, p + kPlayerNetPose, {gm.Address()});
            G<float>(p + kPlayerNetVel) = target_vel[0];
            G<float>(p + kPlayerNetVel + 4) = target_vel[1];
            G<float>(p + kPlayerNetVel + 8) = target_vel[2];
            G<uint8_t>(p + kPlayerNetValid) = 1;
        }
    }
}

}  // namespace

// AI manager creation: thiscall(arg), ret 4 (called at 0x0294F1 during city load).
// Guarantee [cfg + 0x10D] == 1 and the AI road graph ([0x5587E0]) is present whenever RaceData has AI bots
// (ordered/circuit race opponents or CareerCruiseMode roaming Hookmen), and verify guest bots are visible.
X86_EXTERN_FUNC(__imp__sub_001E43C0);
X86_FUNC(sub_001E43C0) {
    const uint32_t self = ctx.ecx;
    const uint32_t cfg = R32(kGameConfig);
    const uint32_t race_holder = R32(0x533E24);
    const uint32_t race_data = race_holder ? R32(race_holder + 4) : 0;
    const uint32_t expected_bots = race_data ? R32(race_data + 0x18) : 0;
    if (IsNetworkGame() && cfg && expected_bots > 0) {
        G<uint8_t>(cfg + 0x10D) = 1;
        if (R32(0x5587E0) == 0) {
            if (const uint32_t mem = CallGuest(ctx, 0x1B3B90, {0x64})) {
                ThisCall(ctx, 0x2B8B20, mem, {});
                if (const uint32_t graph = R32(0x5587E0)) {
                    const uint32_t city_name = CallGuest(ctx, 0x2693F0, {});
                    ThisCall(ctx, 0x2BA1B0, graph, {city_name, 1});
                }
            }
        }
    }
    __imp__sub_001E43C0(ctx, base);
    if (IsNetworkGame() && self) {
        const uint32_t created = R32(self);
        LOGI("net_cars: ai_mgr::CreateBots created %u/%u AI bots (party_state=%u)", created, expected_bots,
             unsigned(party::Snapshot().state));
        // Ensure every created AI bot's car model active/visible flag ([model + 0x12D]) is enabled on guests.
        if (created > 0) {
            if (const uint32_t ai_base = R32(self + 8)) {
                for (uint32_t i = 0; i < std::min<uint32_t>(created, kMaxBots); ++i) {
                    const uint32_t racer = ai_base + i * kAiStride + kAiRacerOff;
                    const uint32_t car = R32(racer + kRacerCar);
                    const uint32_t model = car ? R32(car + 0x0C) : 0;
                    if (model && G<uint8_t>(model + 0x12D) == 0) G<uint8_t>(model + 0x12D) = 1;
                }
            }
        }
    }
}

// AI manager per-frame tick: thiscall(), ret 0.
// On party guests in a multiplayer session, suppress local AI driving/thinking/stuck-respawn so the host's
// authoritative MCB1 physics stream is the single source of truth for every racing bot and roaming Hookman.
X86_EXTERN_FUNC(__imp__sub_001E4840);
X86_FUNC(sub_001E4840) {
    if (IsNetworkGame() && party::Active() && party::Snapshot().state == party::State::Joined) {
        Return(ctx, 0, 0);
        return;
    }
    __imp__sub_001E4840(ctx, base);
}

namespace net_cars {

void Reset() {
    g_player_tracks = {};
    g_has_local_prev = false;
    g_local_vel = {};
    g_diag_count = 0;
    g_host_last_ai_mgr = 0;
    g_host_last_ai_count = 0;
    g_host_bot_prev = {};
    g_host_bots_buf.clear();
    g_guest_last_frame_s = 0.0;
    ResetBotGuestState();
    party_npcs::ClearRaceState();
}

void Tick(X86Context& ctx, uint32_t stage) {
    if (!IsNetworkGame() || stage != kCityStage) {
        if (g_has_local_prev || g_host_last_ai_mgr != 0 || g_guest_epoch != 0) Reset();
        return;
    }

    const double now_s = NowSeconds();
    SyncHumanPlayers(ctx, now_s);

    if (!party::Active()) return;
    const uint32_t ai_mgr = R32(kAiManager);
    if (!ai_mgr) return;
    const uint32_t ai_count = std::min<uint32_t>(R32(ai_mgr), kMaxBots);
    const uint32_t ai_base = R32(ai_mgr + 8);
    if (!ai_count || !ai_base) return;

    const uint8_t city = CurrentCity();
    const party::Room room = party::Snapshot();
    if (room.state == party::State::Hosting) {
        SyncHostBots(ai_mgr, ai_count, ai_base, city);
    } else if (room.state == party::State::Joined) {
        ApplyGuestBots(ctx, ai_count, ai_base, city, now_s);
    }
}

}  // namespace net_cars
