#include "game/ragdoll.h"

#include <algorithm>
#include <cmath>

namespace ragdoll {

using scene::Dot;
using scene::operator+;
using scene::operator-;
using scene::operator*;

namespace {

constexpr float kGravity = 9.81f, kStep = 1 / 180.0f;  // of the simulation, in seconds
constexpr int kMostSteps = 12, kPasses = 10;

// of the points: how much of a ball is around each, in metres, and how heavy it is, in kilograms
constexpr std::array<float, kPoints> kRadius = {0.11f, 0.11f, 0.12f, 0.07f, 0.09f, 0.09f, 0.10f, 0.05f, 0.04f,
                                                0.05f, 0.04f, 0.06f, 0.05f, 0.03f, 0.06f, 0.05f, 0.03f};
constexpr std::array<float, kPoints> kMass = {10, 10, 12, 6, 6, 6, 5, 2.5f, 1.5f, 2.5f, 1.5f, 6, 2.5f, 1, 6, 2.5f, 1};

// where each point is: a bone, and how far from its joint
struct Fixed {
    Bone bone;
    Vec3 away{};
};
constexpr Vec3 kToe = {0, -0.055f, 0.15f};
constexpr std::array<Fixed, kPoints> kOf = {{{kHipL},
                                             {kHipR},
                                             {kSpine2},
                                             {kNeck},
                                             {kShoulderL},
                                             {kShoulderR},
                                             {kHead, {0, 0.13f, 0.02f}},
                                             {kElbowL},
                                             {kWristL},
                                             {kElbowR},
                                             {kWristR},
                                             {kKneeL},
                                             {kAnkleL},
                                             {kAnkleL, kToe},
                                             {kKneeR},
                                             {kAnkleR},
                                             {kAnkleR, kToe}}};

Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
float Length(const Vec3& v) { return std::sqrt(Dot(v, v)); }
Vec3 Unit(const Vec3& v) {
    const float length = Length(v);
    return length > 1e-6f ? v * (1 / length) : Vec3{0, 1, 0};
}
Vec3 Mix(const Vec3& a, const Vec3& b, float t) { return a + (b - a) * t; }

// the smallest turn from one direction to another
Quat FromTo(const Vec3& from, const Vec3& to) {
    const Vec3 a = Unit(from), b = Unit(to);
    Vec3 axis = Cross(a, b);
    float w = 1 + Dot(a, b);
    if (w < 1e-4f) axis = Cross(a, std::abs(a[0]) < 0.8f ? Vec3{1, 0, 0} : Vec3{0, 1, 0}), w = 0;
    const float size = std::sqrt(Dot(axis, axis) + w * w);
    return {axis[0] / size, axis[1] / size, axis[2] / size, w / size};
}

// how a part that three points hold is turned: across, and up
Quat Held(const Vec3& across, const Vec3& up) {
    const Vec3 x = Unit(across), z = Unit(Cross(x, up));
    return FromAxes({x, Cross(z, x), z});
}

using Places = std::array<Vec3, kPoints>;
Quat Hips(const Places& p) { return Held(p[kHipLp] - p[kHipRp], p[kWaist] - (p[kHipLp] + p[kHipRp]) * 0.5f); }
Quat Chest(const Places& p) { return Held(p[kShoulderLp] - p[kShoulderRp], p[kNeckP] - p[kWaist]); }

Vehicle::At Mix(const Vehicle::At& a, const Vehicle::At& b, float t) {
    Vehicle::At out{.place = Mix(a.place, b.place, t)};
    for (size_t i = 0; i < 3; i++) out.axes[i] = Mix(a.axes[i], b.axes[i], t);
    return out;
}
Vec3 Inside(const Vehicle::At& at, const Vec3& place) {
    const Vec3 to = place - at.place;
    return {Dot(to, at.axes[0]), Dot(to, at.axes[1]), Dot(to, at.axes[2])};
}
Vec3 Outside(const Vehicle::At& at, const Vec3& v) { return at.axes[0] * v[0] + at.axes[1] * v[1] + at.axes[2] * v[2]; }

}  // namespace

Quat operator*(const Quat& a, const Quat& b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

Quat Inverse(const Quat& q) { return {-q.x, -q.y, -q.z, q.w}; }

Vec3 Turn(const Quat& q, const Vec3& v) {
    const Vec3 u{q.x, q.y, q.z}, t = Cross(u, v) * 2;
    return v + t * q.w + Cross(u, t);
}

Quat Slerp(const Quat& a, Quat b, float t) {
    float cosine = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (cosine < 0) b = {-b.x, -b.y, -b.z, -b.w}, cosine = -cosine;
    float from = 1 - t, to = t;
    if (cosine < 0.9995f) {
        const float angle = std::acos(cosine);
        from = std::sin(from * angle), to = std::sin(to * angle);
    }
    const Quat q{a.x * from + b.x * to, a.y * from + b.y * to, a.z * from + b.z * to, a.w * from + b.w * to};
    const float size = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return {q.x / size, q.y / size, q.z / size, q.w / size};
}

Quat FromAxes(const std::array<Vec3, 3>& a) {
    // the largest part first, for the others are divided by it
    const float w = 1 + a[0][0] + a[1][1] + a[2][2], x = 1 + a[0][0] - a[1][1] - a[2][2],
                y = 1 - a[0][0] + a[1][1] - a[2][2], z = 1 - a[0][0] - a[1][1] + a[2][2];
    Quat q;
    if (w >= x && w >= y && w >= z)
        q = {a[1][2] - a[2][1], a[2][0] - a[0][2], a[0][1] - a[1][0], w};
    else if (x >= y && x >= z)
        q = {x, a[0][1] + a[1][0], a[2][0] + a[0][2], a[1][2] - a[2][1]};
    else if (y >= z)
        q = {a[0][1] + a[1][0], y, a[1][2] + a[2][1], a[2][0] - a[0][2]};
    else
        q = {a[2][0] + a[0][2], a[1][2] + a[2][1], z, a[0][1] - a[1][0]};
    const float size = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return {q.x / size, q.y / size, q.z / size, q.w / size};
}

std::array<Vec3, 3> Axes(const Quat& q) { return {Turn(q, {1, 0, 0}), Turn(q, {0, 1, 0}), Turn(q, {0, 0, 1})}; }

// Each bone turns against the one that carries it: two bodies that lie on opposite sides would fold through themselves
// if every bone took the shortest way of its own.
Pose Between(const Pose& from, const Pose& to, const Shape& shape, float t) {
    Pose out;
    out.turns[kRoot] = Slerp(from.turns[kRoot], to.turns[kRoot], t);
    out.places[kRoot] = Mix(from.places[kRoot], to.places[kRoot], t);
    for (size_t i = 1; i < kBones; i++) {
        const size_t p = kParents[i];
        const Quat a = Inverse(from.turns[p]) * from.turns[i], b = Inverse(to.turns[p]) * to.turns[i];
        out.turns[i] = out.turns[p] * Slerp(a, b, t);
        out.places[i] = out.places[p] + Turn(out.turns[p], shape[i]);
    }
    return out;
}

Pose Moved(const Pose& pose, const Quat& turn, const Vec3& from, const Vec3& to) {
    Pose out;
    for (size_t i = 0; i < kBones; i++) {
        out.turns[i] = turn * pose.turns[i];
        out.places[i] = to + Turn(turn, pose.places[i] - from);
    }
    return out;
}

// The box is cut to a car's outline from the side: bonnet, windscreen, roof and boot
Touch Touches(const Vehicle& vehicle, const Vehicle::At& at, const Vec3& place, float radius) {
    const Vec3 p = Inside(at, place);
    const auto& [low, high] = std::pair(vehicle.low, vehicle.high);
    if (p[0] < low[0] - radius || p[0] > high[0] + radius || p[2] < low[2] - radius || p[2] > high[2] + radius)
        return {};
    if (p[1] < low[1] - radius || p[1] > high[1] + radius) return {};
    struct Corner {
        float along, up;  // of the box: 0 at its front and its bottom
    };
    constexpr Corner kOutline[] = {{0, 0}, {0, 0.45f}, {0.42f, 1}, {0.68f, 1}, {1, 0.68f}, {1, 0}};
    constexpr size_t kCorners = std::size(kOutline);
    const float side = std::min(high[0] - p[0], p[0] - low[0]) + radius;
    Touch touch{side, at.axes[0] * (high[0] - p[0] < p[0] - low[0] ? 1.0f : -1.0f)};
    for (size_t i = 0; i < kCorners; i++) {
        const Corner a = kOutline[i], b = kOutline[(i + 1) % kCorners];
        const float az = low[2] + (high[2] - low[2]) * a.along, ay = low[1] + (high[1] - low[1]) * a.up;
        const float bz = low[2] + (high[2] - low[2]) * b.along, by = low[1] + (high[1] - low[1]) * b.up;
        const float size = std::hypot(bz - az, by - ay), up = (bz - az) / size, along = -(by - ay) / size;
        const float depth = radius - ((p[2] - az) * along + (p[1] - ay) * up);
        if (depth <= 0) return {};
        if (depth < touch.depth) touch = {depth, at.axes[1] * up + at.axes[2] * along};
    }
    return touch;
}

Body::Body(const Pose& pose, const Shape& shape, const Vec3& speed) : first_(pose), shape_(shape) {
    for (size_t i = 0; i < kPoints; i++)
        start_[i] = pose.places[kOf[i].bone] + Turn(pose.turns[kOf[i].bone], kOf[i].away);
    at_ = was_ = start_;
    speed_.fill(speed);

    // what bones hold keeps its length, as it is now
    constexpr size_t kHeld[][2] = {{kHipLp, kHipRp},        {kHipLp, kWaist},        {kHipRp, kWaist},
                                   {kWaist, kNeckP},        {kWaist, kShoulderLp},   {kWaist, kShoulderRp},
                                   {kNeckP, kShoulderLp},   {kNeckP, kShoulderRp},   {kShoulderLp, kShoulderRp},
                                   {kNeckP, kTop},          {kShoulderLp, kElbowLp}, {kElbowLp, kHandL},
                                   {kShoulderRp, kElbowRp}, {kElbowRp, kHandR},      {kHipLp, kKneeLp},
                                   {kKneeLp, kHeelL},       {kHeelL, kToeL},         {kHipRp, kKneeRp},
                                   {kKneeRp, kHeelR},       {kHeelR, kToeR}};
    for (const auto& [a, b] : kHeld) {
        const float length = Length(at_[a] - at_[b]);
        links_.push_back({a, b, length, length});
    }
    // and what they allow: how near and how far two points get, against a person who stands
    std::array<Vec3, kBones> stands{};
    for (size_t i = 1; i < kBones; i++) stands[i] = stands[kParents[i]] + shape[i];
    auto between = [&](size_t a, size_t b, float least, float most) {
        const float length = Length(stands[kOf[a].bone] + kOf[a].away - stands[kOf[b].bone] - kOf[b].away);
        links_.push_back({a, b, length * least, length * most});
    };
    between(kShoulderLp, kHipLp, 0.78f, 1.1f);
    between(kShoulderRp, kHipRp, 0.78f, 1.1f);
    between(kShoulderLp, kHipRp, 0.78f, 1.1f);
    between(kShoulderRp, kHipLp, 0.78f, 1.1f);
    between(kTop, kShoulderLp, 0.75f, 1.25f);
    between(kTop, kShoulderRp, 0.75f, 1.25f);
    between(kTop, kWaist, 0.88f, 1.05f);
    between(kKneeLp, kToeL, 0.85f, 1.12f);
    between(kKneeRp, kToeR, 0.85f, 1.12f);
    // metres that parts of the body keep from each other
    constexpr float kFar = 9;
    constexpr struct {
        size_t a, b;
        float least;
    } kApart[] = {{kKneeLp, kKneeRp, 0.13f},    {kHeelL, kHeelR, 0.11f},   {kKneeLp, kNeckP, 0.36f},
                  {kKneeRp, kNeckP, 0.36f},     {kKneeLp, kWaist, 0.30f},  {kKneeRp, kWaist, 0.30f},
                  {kHeelL, kHipLp, 0.34f},      {kHeelR, kHipRp, 0.34f},   {kHandL, kShoulderLp, 0.22f},
                  {kHandR, kShoulderRp, 0.22f}, {kElbowLp, kWaist, 0.21f}, {kElbowRp, kWaist, 0.21f},
                  {kHandL, kWaist, 0.19f},      {kHandR, kWaist, 0.19f},   {kHandL, kTop, 0.14f},
                  {kHandR, kTop, 0.14f},        {kHandL, kHipLp, 0.13f},   {kHandR, kHipRp, 0.13f},
                  {kKneeLp, kHipRp, 0.24f},     {kKneeRp, kHipLp, 0.24f}};
    for (const auto& [a, b, least] : kApart) links_.push_back({a, b, least, kFar});

    // A body that nothing bends lies stretched, for its joints have a middle that they go back to
    auto loose = [&](size_t a, size_t b, float least) {
        const float length = Length(stands[kOf[a].bone] + kOf[a].away - stands[kOf[b].bone] - kOf[b].away);
        eases_.push_back({a, b, length * least, kFar});
    };
    for (const auto [shoulder, hip, knee, heel] :
         {std::array{kShoulderLp, kHipLp, kKneeLp, kHeelL}, std::array{kShoulderRp, kHipRp, kKneeRp, kHeelR}}) {
        loose(shoulder, hip, 0.98f);
        loose(shoulder, knee, 0.90f);
        loose(hip, heel, 0.90f);
    }
    loose(kTop, kWaist, 0.98f);
    loose(kShoulderLp, kHandL, 0.75f);
    loose(kShoulderRp, kHandR, 0.75f);
}

Vec3 Body::Speed() const {
    Vec3 sum{};
    float mass = 0;
    for (size_t i = 0; i < kPoints; i++) sum = sum + speed_[i] * kMass[i], mass += kMass[i];
    return sum * (1 / mass);
}

// The joint between two limbs bends one way only: it stays on that side of the line between their ends
void Body::Bend(size_t from, size_t joint, size_t to, const Vec3& way) {
    const Vec3 middle = Mix(at_[from], at_[to], 0.5f);
    const float side = Dot(at_[joint] - middle, way);
    if (side >= 0) return;
    const float a = 1 / kMass[joint], b = 0.25f / kMass[from] + 0.25f / kMass[to], share = -side / (a + b);
    at_[joint] = at_[joint] + way * (share * a);
    at_[from] = at_[from] - way * (share * 0.5f / kMass[from]);
    at_[to] = at_[to] - way * (share * 0.5f / kMass[to]);
}

void Body::Solve(const std::array<float, kPoints>& ground, const std::vector<Plane>& walls) {
    for (int pass = 0; pass < kPasses; pass++) {
        for (const Link& link : links_) {
            const Vec3 to = at_[link.b] - at_[link.a];
            const float length = Length(to), wanted = std::clamp(length, link.least, link.most);
            if (length == wanted || length < 1e-5f) continue;
            const float a = 1 / kMass[link.a], b = 1 / kMass[link.b];
            const Vec3 off = to * ((length - wanted) / length / (a + b));
            at_[link.a] = at_[link.a] + off * a;
            at_[link.b] = at_[link.b] - off * b;
        }
        // knees bend back and elbows ahead, whatever way the limb hangs
        const std::array<Vec3, 3> hips = Axes(Hips(at_)), chest = Axes(Chest(at_));
        auto ahead = [&](const std::array<Vec3, 3>& of, size_t from, size_t to) {
            return Unit(Cross(Unit(at_[to] - at_[from]), of[0]));  // for a limb that hangs down
        };
        Bend(kHipLp, kKneeLp, kHeelL, ahead(hips, kHipLp, kHeelL));
        Bend(kHipRp, kKneeRp, kHeelR, ahead(hips, kHipRp, kHeelR));
        Bend(kShoulderLp, kElbowLp, kHandL, ahead(chest, kShoulderLp, kHandL) * -1);
        Bend(kShoulderRp, kElbowRp, kHandR, ahead(chest, kShoulderRp, kHandR) * -1);
        // a thigh goes back a little only
        for (const auto [hip, knee] : {std::pair(kHipLp, kKneeLp), std::pair(kHipRp, kKneeRp)}) {
            const float back = Dot(at_[knee] - at_[hip], hips[2]) + 0.16f;
            if (back >= 0) continue;
            at_[knee] = at_[knee] - hips[2] * (back * 0.7f);
            at_[hip] = at_[hip] + hips[2] * (back * 0.3f);
        }
        for (size_t i = 0; i < kPoints; i++) {
            for (const Plane& wall : walls) {
                const float deep = kRadius[i] - Dot(at_[i] - wall.place, wall.normal);
                if (deep > 0) at_[i] = at_[i] + wall.normal * std::min(deep, 0.05f);
            }
            const float deep = ground[i] + kRadius[i] - at_[i][1];
            if (deep > 0) at_[i][1] += std::min(deep, 0.05f);
        }
    }
}

void Body::Settle(float step) {
    // as it moves whole: the speed of its middle, and how it spins about it
    Vec3 middle{}, speed{};
    float mass = 0;
    for (size_t i = 0; i < kPoints; i++) {
        middle = middle + at_[i] * kMass[i];
        speed = speed + speed_[i] * kMass[i];
        mass += kMass[i];
    }
    middle = middle * (1 / mass), speed = speed * (1 / mass);
    Vec3 spun{};
    std::array<Vec3, 3> rows{};
    for (size_t i = 0; i < kPoints; i++) {
        const Vec3 r = at_[i] - middle, turn = Cross(r, speed_[i] - speed);
        spun = spun + turn * kMass[i];
        const float square = Dot(r, r);
        for (size_t y = 0; y < 3; y++)
            for (size_t x = 0; x < 3; x++) rows[y][x] += kMass[i] * ((x == y ? square : 0) - r[x] * r[y]);
    }
    const Vec3 a = Cross(rows[1], rows[2]), b = Cross(rows[2], rows[0]), c = Cross(rows[0], rows[1]);
    const float size = Dot(rows[0], a);
    const Vec3 spin = size > 1e-6f ? (a * spun[0] + b * spun[1] + c * spun[2]) * (1 / size) : Vec3{};
    const float part = 1 - std::exp(-step * (on_ >= 6 ? 9.0f : 2.5f));
    for (size_t i = 0; i < kPoints; i++) speed_[i] = Mix(speed_[i], speed + Cross(spin, at_[i] - middle), part);
}

void Body::Step(float seconds, const std::array<float, kPoints>& ground, const std::vector<Plane>& walls,
                const std::vector<Vehicle>& vehicles) {
    constexpr float kSlide = 0.65f, kOn = 0.015f;           // friction, and how near the road is on it
    constexpr float kOut = 2.5f, kHeld = 5, kFastest = 32;  // metres a second out of a vehicle; its grip; the most
    constexpr float kEase = 4;                              // how much a second of what a joint is off its middle
    const int steps = std::clamp(int(std::ceil(seconds / kStep)), 1, kMostSteps);
    const float step = std::min(seconds, kStep * kMostSteps) / float(steps);
    float moved = 0;
    for (int n = 0; n < steps; n++) {
        was_ = at_;
        const std::array<Vec3, kPoints> before = speed_;
        for (size_t i = 0; i < kPoints; i++) {
            speed_[i][1] -= kGravity * step;
            at_[i] = at_[i] + speed_[i] * step;
        }
        for (const Vehicle& vehicle : vehicles) {
            const float t = float(n + 1) / float(steps);
            const Vehicle::At now = Mix(vehicle.before, vehicle.now, t);
            for (size_t i = 0; i < kPoints; i++) {
                const Touch touch = Touches(vehicle, now, at_[i], kRadius[i]);
                if (touch.depth <= 0) continue;
                const Vec3 inside = Inside(now, at_[i]);
                const Vec3 pushed = (vehicle.now.place + Outside(vehicle.now, inside) - vehicle.before.place -
                                     Outside(vehicle.before, inside)) *
                                    (1 / std::max(seconds, 1e-4f));
                const Vec3 slip = pushed - speed_[i];
                const float into = std::max(Dot(slip, touch.out), 0.0f);
                at_[i] = at_[i] + touch.out * std::min(touch.depth, (into + kOut) * step) +
                         (slip - touch.out * Dot(slip, touch.out)) * (step * (1 - std::exp(-kHeld * step)));
            }
        }
        for (const Link& link : eases_) {
            const Vec3 to = at_[link.b] - at_[link.a];
            const float length = Length(to);
            if (length >= link.least || length < 1e-5f) continue;
            const float a = 1 / kMass[link.a], b = 1 / kMass[link.b];
            const Vec3 off = to * ((length - link.least) * (1 - std::exp(-kEase * step)) / length / (a + b));
            at_[link.a] = at_[link.a] + off * a;
            at_[link.b] = at_[link.b] - off * b;
        }
        Solve(ground, walls);
        moved = 0, on_ = 0;
        for (size_t i = 0; i < kPoints; i++) {
            speed_[i] = (at_[i] - was_[i]) * (1 / step);
            if (at_[i][1] < ground[i] + kRadius[i] + kOn) {
                on_++;
                const float fast = std::hypot(speed_[i][0], speed_[i][2]);
                const float slower = kSlide * (kGravity * 2.5f * step + std::max(-before[i][1], 0.0f) * 0.5f);
                const float kept = fast > slower ? 1 - slower / fast : 0;
                speed_[i][0] *= kept, speed_[i][2] *= kept;
                speed_[i][1] = std::min(speed_[i][1], 1.0f);  // the road does not throw it up
            }
            const float fast = Length(speed_[i]);
            if (fast > kFastest) speed_[i] = speed_[i] * (kFastest / fast);
            moved += fast / float(kPoints);
        }
        Settle(step);
    }
    rest_ = moved < 0.25f && on_ >= 4 ? rest_ + seconds : 0;
}

bool Body::FaceDown() const { return Axes(Chest(at_))[2][1] < 0; }

Pose Body::Now() const {
    Pose out;
    const Quat hips = Hips(at_) * Inverse(Hips(start_)), chest = Chest(at_) * Inverse(Chest(start_));
    // a limb goes the way its points do, with no more twist than what carries it
    auto along = [&](const Quat& carrier, size_t from, size_t to) {
        return FromTo(Turn(carrier, start_[to] - start_[from]), at_[to] - at_[from]) * carrier;
    };
    std::array<Quat, kBones> by;
    by[kRoot] = by[kPelvis] = hips;
    by[kSpine1] = Slerp(hips, chest, 0.5f);
    by[kSpine2] = by[kClavicleL] = by[kClavicleR] = chest;
    by[kHead] = along(chest, kNeckP, kTop);
    by[kNeck] = Slerp(chest, by[kHead], 0.5f);
    by[kShoulderL] = along(chest, kShoulderLp, kElbowLp);
    by[kElbowL] = by[kWristL] = by[kIndexL] = along(by[kShoulderL], kElbowLp, kHandL);
    by[kShoulderR] = along(chest, kShoulderRp, kElbowRp);
    by[kElbowR] = by[kWristR] = by[kIndexR] = along(by[kShoulderR], kElbowRp, kHandR);
    by[kHipL] = along(hips, kHipLp, kKneeLp);
    by[kKneeL] = along(by[kHipL], kKneeLp, kHeelL);
    by[kAnkleL] = along(by[kKneeL], kHeelL, kToeL);
    by[kHipR] = along(hips, kHipRp, kKneeRp);
    by[kKneeR] = along(by[kHipR], kKneeRp, kHeelR);
    by[kAnkleR] = along(by[kKneeR], kHeelR, kToeR);
    for (size_t i = 0; i < kBones; i++) out.turns[i] = by[i] * first_.turns[i];
    const Vec3 middle = (at_[kHipLp] + at_[kHipRp]) * 0.5f, first = (start_[kHipLp] + start_[kHipRp]) * 0.5f;
    out.places[kRoot] = middle + Turn(hips, first_.places[kRoot] - first);
    for (size_t i = 1; i < kBones; i++)
        out.places[i] = out.places[kParents[i]] + Turn(out.turns[kParents[i]], shape_[i]);
    return out;
}

}  // namespace ragdoll
