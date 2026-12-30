#include "common/net_motion.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace net_motion {

namespace {

constexpr float kJump = 15;            // metres between two samples that no car drives
constexpr double kLongestGap = 0.5;    // seconds; past it a packet says nothing about how steady the line is
constexpr float kLongestGuess = 0.2f;  // seconds a car goes on without news
constexpr double kFarOff = 0.35;       // seconds between two times that are not run through any more
constexpr double kTimeRate = 3;        // a second: how fast the shown time goes over to the right one
constexpr float kGlideRate = 9;        // the same of a place

Vec3 Mix(const Vec3& a, const Vec3& b, float t) {
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
}

Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

Vec3 Normal(const Vec3& v, const Vec3& otherwise) {
    const float length = std::sqrt(Dot(v, v));
    if (!(length > 1e-4f) || !std::isfinite(length)) return otherwise;
    return {v[0] / length, v[1] / length, v[2] / length};
}

Quat Normal(const Quat& q) {
    const float length = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (!(length > 1e-6f) || !std::isfinite(length)) return {0, 0, 0, 1};
    return {q[0] / length, q[1] / length, q[2] / length, q[3] / length};
}

// the cubic through both places with both speeds, which follows a bend
Vec3 Curve(const Sample& a, const Sample& b, float seconds, float t) {
    const float t2 = t * t, t3 = t2 * t;
    const float pa = 2 * t3 - 3 * t2 + 1, va = (t3 - 2 * t2 + t) * seconds;
    const float pb = 3 * t2 - 2 * t3, vb = (t3 - t2) * seconds;
    Vec3 out;
    for (size_t i = 0; i < 3; i++) out[i] = pa * a.pos[i] + va * a.vel[i] + pb * b.pos[i] + vb * b.vel[i];
    return out;
}

Quat Slerp(const Quat& a, Quat b, float t) {
    float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    if (dot < 0) {  // the shorter way round
        dot = -dot;
        for (float& c : b) c = -c;
    }
    float wa = 1 - t, wb = t;
    if (dot < 0.9995f) {
        const float angle = std::acos(std::min(dot, 1.0f)), sine = std::sin(angle);
        wa = std::sin(wa * angle) / sine;
        wb = std::sin(wb * angle) / sine;
    }
    return Normal(Quat{wa * a[0] + wb * b[0], wa * a[1] + wb * b[1], wa * a[2] + wb * b[2], wa * a[3] + wb * b[3]});
}

Quat Spun(const Quat& q, const Vec3& spin, float seconds) {
    const float speed = std::sqrt(Dot(spin, spin));
    if (!(speed > 1e-4f)) return q;
    const float half = std::min(speed * seconds, 0.5f) / 2, s = std::sin(half) / speed;
    const Quat d{spin[0] * s, spin[1] * s, spin[2] * s, std::cos(half)};
    return Normal(Quat{
        d[3] * q[0] + d[0] * q[3] + d[1] * q[2] - d[2] * q[1], d[3] * q[1] - d[0] * q[2] + d[1] * q[3] + d[2] * q[0],
        d[3] * q[2] + d[0] * q[1] - d[1] * q[0] + d[2] * q[3], d[3] * q[3] - d[0] * q[0] - d[1] * q[1] - d[2] * q[2]});
}

}  // namespace

bool Finite(const Vec3& v) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }

bool Finite(const Sample& s) {
    return Finite(s.pos) && Finite(s.vel) && Finite(s.spin) && std::isfinite(s.speed) &&
           std::all_of(s.turn.begin(), s.turn.end(), [](float c) { return std::isfinite(c); });
}

float Dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

float DistanceSquared(const Vec3& a, const Vec3& b) {
    const Vec3 d{a[0] - b[0], a[1] - b[1], a[2] - b[2]};
    return Dot(d, d);
}

Quat Turn(const Pose& pose) {
    const Vec3 b = Normal(pose.back, {0, 0, 1});
    const Vec3 r = Normal(Cross(pose.up, b), pose.right);
    const Vec3 u = Cross(b, r);
    const float trace = r[0] + u[1] + b[2];
    if (trace > 0) {
        const float s = std::sqrt(trace + 1) * 2;
        return Normal(Quat{(u[2] - b[1]) / s, (b[0] - r[2]) / s, (r[1] - u[0]) / s, s / 4});
    }
    if (r[0] > u[1] && r[0] > b[2]) {
        const float s = std::sqrt(std::max(1 + r[0] - u[1] - b[2], 1e-6f)) * 2;
        return Normal(Quat{s / 4, (u[0] + r[1]) / s, (b[0] + r[2]) / s, (u[2] - b[1]) / s});
    }
    if (u[1] > b[2]) {
        const float s = std::sqrt(std::max(1 + u[1] - r[0] - b[2], 1e-6f)) * 2;
        return Normal(Quat{(u[0] + r[1]) / s, s / 4, (b[1] + u[2]) / s, (b[0] - r[2]) / s});
    }
    const float s = std::sqrt(std::max(1 + b[2] - r[0] - u[1], 1e-6f)) * 2;
    return Normal(Quat{(b[0] + r[2]) / s, (b[1] + u[2]) / s, s / 4, (r[1] - u[0]) / s});
}

Pose At(const Vec3& pos, const Quat& turn) {
    const auto [x, y, z, w] = Normal(turn);
    return {.right = {1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)},
            .up = {2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)},
            .back = {2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)},
            .pos = pos};
}

double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// from the clock, so that what a computer sends after its game started again is no old one
uint32_t NewEpoch() {
    static uint32_t last = uint32_t(Now() * 1000);
    if (!++last) ++last;
    return last;
}

bool Clock::Take(uint16_t seq, uint32_t sent_ms, uint64_t received_ms) {
    if (known_ && int16_t(seq - seq_) <= 0) return false;
    const double sent = sent_ms * 0.001, received = double(received_ms) * 0.001;
    const double ahead = received - sent, off = ahead - ahead_;
    if (!known_ || std::abs(off) > kLongestGap) {
        ahead_ = ahead;
    } else {
        // the quickest packets tell the clocks apart best: down to them at once, up slowly
        ahead_ += off * (off < 0 ? 0.15 : 0.02);
        const double gap = sent - sent_;
        if (gap > 0 && gap < kLongestGap)
            unsteady_ += (std::min(std::abs(received - received_ - gap), 0.1) - unsteady_) * 0.15;
    }
    known_ = true;
    seq_ = seq;
    sent_ = sent;
    received_ = received;
    return true;
}

double Clock::Shown(double now) const { return now - ahead_ - std::clamp(least_ + 2 * unsteady_, least_, most_); }

double Playhead::Next(const Clock& clock, double now) {
    const double right = clock.Shown(now), passed = std::clamp(now - last_, 0.0, 0.25);
    last_ = now;
    if (!known_ || std::abs(right - at_) > kFarOff) {
        known_ = true;
        return at_ = right;
    }
    frame_ += (passed - frame_) * 0.1;  // the frames are shown more evenly than they are begun
    const double step = std::abs(passed - frame_) < frame_ * 0.5 ? frame_ : passed;
    at_ += step;
    at_ += (right - at_) * std::min(kTimeRate * step, 1.0);
    return at_;
}

Sample Toward(const Sample& from, Sample to, float part) {
    to.pos = Mix(from.pos, to.pos, part);
    to.turn = Slerp(from.turn, to.turn, part);
    return to;
}

Sample Glide::Next(Sample at, float seconds) {
    if (known_ && last_.life == at.life) {
        Vec3 off;
        for (size_t i = 0; i < 3; i++) off[i] = last_.pos[i] + (last_.vel[i] + at.vel[i]) * 0.5f * seconds - at.pos[i];
        if (Dot(off, off) < kJump * kJump) {
            const float left = std::exp(-kGlideRate * seconds);
            for (size_t i = 0; i < 3; i++) at.pos[i] += off[i] * left;
            at.turn = Slerp(at.turn, Spun(last_.turn, last_.spin, seconds), left);
        }
    }
    known_ = true;
    last_ = at;
    return at;
}

void Track::Add(const Sample& sample) {
    if (count_) {
        // packets that were lost leave a fast car a long way to go
        const Sample& last = Newest();
        const float way =
            kJump + std::sqrt(Dot(last.vel, last.vel)) * float(std::clamp(sample.sent - last.sent, 0.0, 1.0));
        if (sample.life != last.life || sample.sent < last.sent || DistanceSquared(sample.pos, last.pos) > way * way)
            Clear();
    }
    ring_[next_] = sample;
    next_ = (next_ + 1) % kKept;
    count_ = std::min(count_ + 1, kKept);
}

Sample Track::Shown(double sent) const {
    const Sample& newest = Newest();
    if (sent > newest.sent && count_ > 1) {
        const float late = std::min(float(sent - newest.sent), kLongestGuess), fade = std::exp(-3 * late);
        const float seconds = late * (0.5f + 0.5f * fade);
        Sample out = newest;
        for (size_t i = 0; i < 3; i++) {
            out.pos[i] += newest.vel[i] * seconds;
            out.vel[i] *= fade;
            out.spin[i] *= fade;
        }
        out.turn = Spun(newest.turn, newest.spin, seconds);
        out.speed *= fade;
        return out;
    }
    for (unsigned n = 1; n < count_; n++) {
        const Sample &a = Back(n), &b = Back(n - 1);
        if (sent < a.sent && n + 1 < count_) continue;
        const float seconds = float(std::max(b.sent - a.sent, 1e-4));
        const float t = std::clamp(float(sent - a.sent) / seconds, 0.0f, 1.0f);
        Sample out = t < 0.5f ? a : b;
        out.pos = Curve(a, b, seconds, t);
        out.vel = Mix(a.vel, b.vel, t);
        out.spin = Mix(a.spin, b.spin, t);
        out.turn = Slerp(a.turn, b.turn, t);
        out.speed = a.speed + (b.speed - a.speed) * t;
        return out;
    }
    return newest;
}

}  // namespace net_motion
