// High-frequency remote player vehicle smoothing:
// - Publishes local car transform + world velocity at 40 Hz over UDP 31031 (relayed by party host).
// - Smooths every remote player's car matrix ([body + 0x10]) at full 60-144 fps using:
//   * Rolling 8-sample ring buffer with adaptive jitter-based playout delay (45-110 ms)
//   * Cubic Hermite spline interpolation (position + velocity -> natural corner arcs)
//   * Orthonormalized 3x3 orientation slerp (no skew or scale drift)
//   * Short velocity-damped dead-reckoning (up to 140 ms) through VPN jitter spikes
//   * Fallback smoothing of native System Link ticks even when a peer is not on UDP 31031
//   * Immediate snap on > 15 m divergence (respawn / reset)
#include "game/net_cars.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>

#include "common/party.h"
#include "common/party_npcs.h"
#include "game/menus.h"
#include "xdk/hle.h"

using namespace kernel;
using menus::ThisCall;

namespace net_cars {
namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kGameConfig = 0x53F2E0;  // +0x108 isNetworkGame, +0x3D8 local player slot
constexpr uint32_t kPlayerRoot = 0x558814;  // +0x28 player count, 0x2BD910 GetPlayer(i)
constexpr uint32_t kAiManager = 0x534074;   // +0 count, +8 AI array (stride 0x43C, racer at +0xC)
constexpr uint32_t kAiStride = 0x43C;
constexpr uint32_t kAiRacerOff = 0x0C;
constexpr uint32_t kCityStage = 2;
constexpr unsigned kMaxPlayers = 8;
constexpr unsigned kAiSlotBase = 8;
constexpr unsigned kMaxSlots = 16;  // 0..7 human players, 8..15 AI opponents
constexpr unsigned kHistorySize = 8;
constexpr float kSnapDistSq = 15.0f * 15.0f;

using Vec3 = std::array<float, 3>;

struct Pose {
    Vec3 right{1, 0, 0};
    Vec3 up{0, 1, 0};
    Vec3 forward{0, 0, 1};
    Vec3 pos{};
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
    uint32_t last_sender_ms = 0;
    double last_arrival_s = 0.0;
    double jitter_s = 0.015;
    Pose last_native{};
    bool has_native = false;
    Pose last_written{};
    bool has_written = false;
};

std::array<RemoteTrack, kMaxSlots> g_tracks{};
Vec3 g_local_prev_pos{};
Vec3 g_local_vel{};
double g_local_prev_s = 0.0;
bool g_has_local_prev = false;
std::array<Vec3, kMaxPlayers> g_ai_prev_pos{};
std::array<Vec3, kMaxPlayers> g_ai_vel{};
std::array<double, kMaxPlayers> g_ai_prev_s{};
std::array<bool, kMaxPlayers> g_has_ai_prev{};

double NowSeconds() {
    using namespace std::chrono;
    return duration<double>(Clock::now().time_since_epoch()).count();
}

bool IsNetworkGame() {
    const uint32_t cfg = R32(kGameConfig);
    return cfg && G<uint8_t>(cfg + 0x108) != 0;
}

float DistSq(const Vec3& a, const Vec3& b) {
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return dx * dx + dy * dy + dz * dz;
}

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

bool ReadPose(uint32_t mat_va, Pose& out) {
    for (int i = 0; i < 3; ++i) {
        out.right[size_t(i)] = G<float>(mat_va + uint32_t(i * 4));
        out.up[size_t(i)] = G<float>(mat_va + 12 + uint32_t(i * 4));
        out.forward[size_t(i)] = G<float>(mat_va + 24 + uint32_t(i * 4));
        out.pos[size_t(i)] = G<float>(mat_va + 36 + uint32_t(i * 4));
    }
    return std::isfinite(out.pos[0]) && std::isfinite(out.pos[1]) && std::isfinite(out.pos[2]);
}

void WritePose(uint32_t mat_va, const Pose& p) {
    for (int i = 0; i < 3; ++i) {
        G<float>(mat_va + uint32_t(i * 4)) = p.right[size_t(i)];
        G<float>(mat_va + 12 + uint32_t(i * 4)) = p.up[size_t(i)];
        G<float>(mat_va + 24 + uint32_t(i * 4)) = p.forward[size_t(i)];
        G<float>(mat_va + 36 + uint32_t(i * 4)) = p.pos[size_t(i)];
    }
}

void PushSample(RemoteTrack& tr, const BufferedSample& s) {
    if (tr.count > 0) {
        const BufferedSample& prev = tr.ring[(tr.head + kHistorySize - 1) % kHistorySize];
        if (DistSq(prev.pos, s.pos) > kSnapDistSq) {
            // Teleport / respawn: reset history so we snap cleanly without flying across the city.
            tr.count = 0;
            tr.head = 0;
        }
    }
    tr.ring[tr.head] = s;
    tr.head = (tr.head + 1) % kHistorySize;
    if (tr.count < kHistorySize) ++tr.count;
}

const BufferedSample& SampleAt(const RemoteTrack& tr, unsigned oldest_idx) {
    const unsigned base = (tr.head + kHistorySize - tr.count) % kHistorySize;
    return tr.ring[(base + oldest_idx) % kHistorySize];
}

bool EvaluateTrack(const RemoteTrack& tr, double now_s, Pose& out) {
    if (tr.count == 0) return false;
    const BufferedSample& newest = SampleAt(tr, tr.count - 1);
    if (tr.count == 1) {
        out = {newest.right, newest.up, newest.forward, newest.pos};
        return true;
    }

    const double delay = std::clamp(0.045 + 1.5 * tr.jitter_s, 0.045, 0.110);
    const double render_t = now_s - delay;

    // Case 1: Interpolate between bracketing samples using Cubic Hermite spline + orthonormalized slerp.
    if (render_t <= newest.time_s) {
        for (unsigned i = tr.count - 1; i > 0; --i) {
            const BufferedSample& a = SampleAt(tr, i - 1);
            const BufferedSample& b = SampleAt(tr, i);
            if (render_t >= a.time_s || i == 1) {
                const float dt = float(std::max(b.time_s - a.time_s, 1e-4));
                const float u = std::clamp(float((render_t - a.time_s) / dt), 0.0f, 1.0f);
                out.pos = Hermite(a.pos, a.vel, b.pos, b.vel, dt, u);
                BlendBasis(a.up, a.forward, b.up, b.forward, u, out);
                return true;
            }
        }
    }

    // Case 2: Short velocity-damped dead-reckoning (up to 140 ms) through brief VPN jitter spikes.
    const float extra = std::clamp(float(render_t - newest.time_s), 0.0f, 0.140f);
    const float damp = std::exp(-3.5f * extra);
    const float eff_dt = extra * (0.5f + 0.5f * damp);
    out.right = newest.right;
    out.up = newest.up;
    out.forward = newest.forward;
    for (int i = 0; i < 3; ++i) out.pos[size_t(i)] = newest.pos[size_t(i)] + newest.vel[size_t(i)] * eff_dt;
    return true;
}

}  // namespace

void Reset() {
    g_tracks = {};
    g_has_local_prev = false;
    g_local_vel = {};
    g_has_ai_prev = {};
    g_ai_vel = {};
}

void Tick(X86Context& ctx, uint32_t stage) {
    if (!IsNetworkGame() || stage != kCityStage) {
        Reset();
        return;
    }

    const uint32_t root = R32(kPlayerRoot);
    const uint32_t cfg = R32(kGameConfig);
    if (!root || !cfg) return;

    const uint32_t count = std::min<uint32_t>(R32(root + 0x28), kMaxPlayers);
    const uint32_t local_slot = R32(cfg + 0x3D8);
    const double now_s = NowSeconds();

    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t p = ThisCall(ctx, 0x2BD910, root, {i});
        const uint32_t car = p ? R32(p + 0x14) : 0;
        const uint32_t body = car ? R32(car + 0x1C) : 0;
        if (!body) continue;
        const uint32_t mat_va = body + 0x10;

        Pose cur{};
        if (!ReadPose(mat_va, cur)) continue;

        if (i == local_slot) {
            if (g_has_local_prev) {
                const float dt = float(now_s - g_local_prev_s);
                if (dt > 0.002f && dt < 0.25f) {
                    Vec3 inst_vel{};
                    for (int k = 0; k < 3; ++k)
                        inst_vel[size_t(k)] = (cur.pos[size_t(k)] - g_local_prev_pos[size_t(k)]) / dt;
                    // Clamp extreme spikes (respawn) and lightly filter velocity for clean Hermite tangents.
                    if (DistSq(inst_vel, {0, 0, 0}) < 140.0f * 140.0f) {
                        g_local_vel = Lerp(g_local_vel, inst_vel, 0.45f);
                    } else {
                        g_local_vel = {};
                    }
                }
            }
            g_local_prev_pos = cur.pos;
            g_local_prev_s = now_s;
            g_has_local_prev = true;
            party_npcs::PublishLocalCar(uint8_t(i), cur.pos, g_local_vel, cur.right, cur.up, cur.forward);
            continue;
        }

        RemoteTrack& tr = g_tracks[i];

        // Source A: High-frequency 40 Hz UDP snapshot via companion channel.
        party_npcs::CarSample udp{};
        if (party_npcs::LatestRemoteCar(uint8_t(i), udp)) {
            if (udp.seq != tr.last_udp_seq) {
                if (tr.last_udp_seq != 0 && tr.last_arrival_s > 0.0) {
                    const double arr_dt = now_s - tr.last_arrival_s;
                    const double snd_dt = double(udp.sender_ms - tr.last_sender_ms) * 0.001;
                    if (snd_dt > 0.0 && snd_dt < 0.5) {
                        const double diff = std::abs(arr_dt - snd_dt);
                        tr.jitter_s += (std::min(diff, 0.08) - tr.jitter_s) * 0.15;
                    }
                }
                tr.last_udp_seq = udp.seq;
                tr.last_sender_ms = udp.sender_ms;
                tr.last_arrival_s = now_s;
                PushSample(tr, {now_s, udp.pos, udp.vel, udp.right, udp.up, udp.forward});
            }
        } else {
            // Source B: Fallback smoothing of native System Link matrix updates when UDP 31031 isn't active.
            const bool changed_from_written = !tr.has_written || DistSq(cur.pos, tr.last_written.pos) > 0.0004f;
            if (changed_from_written) {
                Vec3 vel{};
                if (tr.has_native) {
                    const float dt = float(now_s - tr.last_arrival_s);
                    if (dt > 0.01f && dt < 0.5f && DistSq(cur.pos, tr.last_native.pos) < kSnapDistSq) {
                        for (int k = 0; k < 3; ++k)
                            vel[size_t(k)] = (cur.pos[size_t(k)] - tr.last_native.pos[size_t(k)]) / dt;
                    }
                }
                tr.last_native = cur;
                tr.last_arrival_s = now_s;
                tr.has_native = true;
                PushSample(tr, {now_s, cur.pos, vel, cur.right, cur.up, cur.forward});
            }
        }

        Pose smoothed{};
        if (EvaluateTrack(tr, now_s, smoothed)) {
            WritePose(mat_va, smoothed);
            tr.last_written = smoothed;
            tr.has_written = true;
        }
    }

    // Also synchronize multiplayer AI opponent bots (host -> guests) on slots 8..15 using the same Hermite + Slerp.
    if (!party::Active()) return;
    const uint32_t ai_mgr = R32(kAiManager);
    if (!ai_mgr) return;
    const uint32_t ai_count = std::min<uint32_t>(R32(ai_mgr), kMaxPlayers);
    const uint32_t ai_base = R32(ai_mgr + 8);
    if (!ai_count || !ai_base) return;

    const party::Room room = party::Snapshot();
    const bool is_host = (room.state == party::State::Hosting);

    for (uint32_t i = 0; i < ai_count; ++i) {
        const uint32_t racer = ai_base + i * kAiStride + kAiRacerOff;
        const uint32_t car = R32(racer + 0x14);
        const uint32_t body = car ? R32(car + 0x1C) : 0;
        if (!body) continue;
        const uint32_t mat_va = body + 0x10;

        Pose cur{};
        if (!ReadPose(mat_va, cur)) continue;

        const uint8_t slot = uint8_t(kAiSlotBase + i);
        if (is_host) {
            if (g_has_ai_prev[i]) {
                const float dt = float(now_s - g_ai_prev_s[i]);
                if (dt > 0.002f && dt < 0.25f) {
                    Vec3 inst_vel{};
                    for (int k = 0; k < 3; ++k)
                        inst_vel[size_t(k)] = (cur.pos[size_t(k)] - g_ai_prev_pos[i][size_t(k)]) / dt;
                    if (DistSq(inst_vel, {0, 0, 0}) < 140.0f * 140.0f) {
                        g_ai_vel[i] = Lerp(g_ai_vel[i], inst_vel, 0.45f);
                    } else {
                        g_ai_vel[i] = {};
                    }
                }
            }
            g_ai_prev_pos[i] = cur.pos;
            g_ai_prev_s[i] = now_s;
            g_has_ai_prev[i] = true;
            party_npcs::PublishLocalCar(slot, cur.pos, g_ai_vel[i], cur.right, cur.up, cur.forward);
            continue;
        }

        RemoteTrack& tr = g_tracks[slot];
        party_npcs::CarSample udp{};
        if (party_npcs::LatestRemoteCar(slot, udp) && udp.seq != tr.last_udp_seq) {
            if (tr.last_udp_seq != 0 && tr.last_arrival_s > 0.0) {
                const double arr_dt = now_s - tr.last_arrival_s;
                const double snd_dt = double(udp.sender_ms - tr.last_sender_ms) * 0.001;
                if (snd_dt > 0.0 && snd_dt < 0.5) {
                    const double diff = std::abs(arr_dt - snd_dt);
                    tr.jitter_s += (std::min(diff, 0.08) - tr.jitter_s) * 0.15;
                }
            }
            tr.last_udp_seq = udp.seq;
            tr.last_sender_ms = udp.sender_ms;
            tr.last_arrival_s = now_s;
            PushSample(tr, {now_s, udp.pos, udp.vel, udp.right, udp.up, udp.forward});
        }

        Pose smoothed{};
        if (EvaluateTrack(tr, now_s, smoothed)) {
            WritePose(mat_va, smoothed);
            tr.last_written = smoothed;
            tr.has_written = true;
        }
    }
}

}  // namespace net_cars
