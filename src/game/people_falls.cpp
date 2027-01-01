// People that a car touches fall. The console's always get out of the way or, too slow for that, stand inside the car.
// Here such a person becomes a loose body (ragdoll.h) that the car throws and the road stops, and gets up when no car
// is near: with the end of the game's own dive, which has people lie on their face and stand up from there.
#include "game/people_falls.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <vector>

#include "common/effects.h"
#include "common/frame_rate.h"
#include "game/city_parts.h"
#include "game/city_rays.h"
#include "game/menus.h"
#include "game/motion.h"
#include "game/people_motion.h"
#include "game/race_cars.h"
#include "game/ragdoll.h"
#include "xdk/hle.h"

using namespace kernel;
using namespace scene;
using city_parts::Read;
using menus::ThisCall;
using ragdoll::Pose;
using ragdoll::Vehicle;

namespace {

// of what keeps those who walk: a list of them, and its length
constexpr uint32_t kPeople = 0x4, kCount = 0x8;

// of a person
constexpr uint32_t kDrawn = 0x14;   // where what the picture's code calls it begins
constexpr uint32_t kMatrix = 0xE4;  // rows across, up and ahead, and the place
constexpr uint32_t kBody = 0xC8;    // its skeleton at +0x38 and its animations at +0x40
constexpr uint32_t kPlayer = 0xD8;  // of its animation
constexpr uint32_t kPlace = 0x108, kHeading = 0x114, kTarget = 0x12C, kMoved = 0x138;  // in the last update
constexpr uint32_t kFlags = 0x148, kWaits = 0x10, kActs = 0x40;                        // in a scene of the game's
constexpr uint32_t kSequence = 0x15C, kSequenceAt = 0x168, kIdle = 5;                  // of animations
constexpr uint32_t kFindsRoad = 0x181;                                                 // its place follows the ground
// of the player: the animation, the next one, the frame and how many an update goes on
constexpr uint32_t kPlayed = 0x4, kFrame = 0xC, kSpeed = 0x10;
constexpr uint32_t kClip = 0x4, kNumber = 0x8;  // of an animation

// of a skeleton: its bones as they were made, and in the world, rows and place, by the matrix that it stands in
constexpr uint32_t kSkeleton = 0x38, kMade = 0x4, kInWorld = 0xC, kStands = 0x10, kInWorldSize = 0x30;
constexpr uint32_t kMadeBones = 0x8, kMadeCount = 0, kMadeBoneSize = 0x44, kMadeAway = 0x20;

constexpr uint32_t kSetPose = 0x373150;    // of a clip: thiscall(skeleton, frame)
constexpr uint32_t kUpdateSkeleton = 0x8;  // of its vtable: thiscall()
constexpr uint32_t kRootMoved = 0x22B0C0;  // by the player's animation so far: thiscall(out)
constexpr uint32_t kStart = 0x224DF0;      // of the sequence: thiscall(animation, then, at last)
constexpr uint32_t kFind = 0x228180;       // of the body's animations: thiscall(number)
constexpr uint32_t kAnimations = 0x40, kDive = 3, kSquat = 19, kNone = 0x18, kRun = 2;
constexpr float kPropsAt = 23, kSquatsAt = 90;  // frames: of the dive, on hands and knees; the last down in the squat

constexpr uint32_t kCells = 0x5587D8, kMoveCell = 0x2B74B0;  // the city's cells, thiscall(what of it lies there)
constexpr uint32_t kInCell = 0x4;
constexpr uint32_t kSetDetail = 0x223A30;  // by how far it is: thiscall()

// a car in traffic
constexpr uint32_t kTraffic = 0x44D1B4, kTrafficAxes = 0x24, kTrafficModel = 0x128, kTrafficRadius = 0x270;

struct Fall {
    ragdoll::Shape shape;
    Pose shown;                         // as last drawn
    std::optional<ragdoll::Body> body;  // none once the person gets up
    Pose lay;                           // as they did before that
    std::optional<Pose> props;          // on their hands, if they lay on their face
    float rises = 0;                    // seconds since then
    Vec3 stands{};                      // where
    std::array<float, ragdoll::kPoints> ground{};
    std::optional<ragdoll::Plane> wall;
};
std::map<uint32_t, Fall> g_falls;  // by person

std::map<uint32_t, Vehicle::At> g_were;  // the vehicles in the last update
std::vector<Vehicle> g_vehicles;

std::vector<uint32_t> g_lists;  // the game keeps them in two lists, updated one after the other
struct Knocked {
    Vec3 velocity;
    int rounds = 0;  // of both lists that it has seen
};
std::map<uint32_t, Knocked> g_knocked;  // by something else than a car, in the next update

float Seconds() { return frame_rate::ConsoleFrames() / 30; }

void SeeVehicles() {
    std::map<uint32_t, Vehicle::At> are;
    g_vehicles.clear();
    auto add = [&](uint32_t id, const Vehicle::At& now, const Vec3& low, const Vec3& high) {
        const auto was = g_were.find(id);
        const Vehicle::At before = was == g_were.end() ? now : was->second;
        const Vec3 moved = now.place - before.place;
        constexpr float kJump = 8;  // metres in an update: it was put somewhere else
        g_vehicles.push_back({Dot(moved, moved) < kJump * kJump ? before : now, now, low, high});
        are[id] = now;
    };
    for (const race_cars::Car& car : race_cars::List()) add(car.drawing, {car.axes, car.place}, car.low, car.high);
    city_parts::ForEach(city_parts::kTraffic, kTraffic, [&](uint32_t it) {
        const uint32_t model = R32(it + kTrafficModel), axes = it + kTrafficAxes;
        if (!model) return;
        const float along = G<float>(model + kTrafficRadius) * 0.92f;
        add(it, {{Read(axes), Read(axes + 12), Read(axes + 24)}, Read(axes + 36)}, {-0.9f, 0.3f, -along},
            {0.9f, 1.45f, along});
    });
    g_were = std::move(are);
}

Pose ReadPose(uint32_t skeleton) {
    Pose pose;
    for (uint32_t i = 0; i < ragdoll::kBones; i++) {
        const uint32_t bone = R32(skeleton + kInWorld) + i * kInWorldSize;
        pose.turns[i] = ragdoll::FromAxes({Read(bone), Read(bone + 12), Read(bone + 24)});
        pose.places[i] = Read(bone + 36);
    }
    return pose;
}

void WritePose(uint32_t skeleton, const Pose& pose) {
    for (uint32_t i = 0; i < ragdoll::kBones; i++) {
        const uint32_t bone = R32(skeleton + kInWorld) + i * kInWorldSize;
        const std::array<Vec3, 3> axes = ragdoll::Axes(pose.turns[i]);
        for (uint32_t row = 0; row < 4; row++)
            for (uint32_t c = 0; c < 3; c++)
                G<float>(bone + row * 12 + c * 4) = row < 3 ? axes[row][c] : pose.places[i][c];
    }
}

uint32_t Skeleton(uint32_t person) { return R32(R32(person + kBody) + kSkeleton); }

// The person as the animation has it now, whether it is in the picture or not. As at 0x223ED0
Pose Animated(X86Context& ctx, uint32_t person) {
    const uint32_t skeleton = Skeleton(person), player = R32(person + kPlayer);
    const uint32_t stood = R32(skeleton + kStands);
    ctx.esp -= 0x40;
    const uint32_t matrix = ctx.esp, moved = ctx.esp + 0x30;
    ThisCall(ctx, kRootMoved, player, {moved});
    const Vec3 way = Read(moved);
    Vec3 place = Read(person + kMatrix + 36);
    for (uint32_t row = 0; row < 3; row++) {
        const Vec3 axis = Read(person + kMatrix + row * 12);
        for (uint32_t c = 0; c < 3; c++) G<float>(matrix + row * 12 + c * 4) = axis[c];
        place = place - axis * way[row];
    }
    for (uint32_t c = 0; c < 3; c++) G<float>(matrix + 36 + c * 4) = place[c];
    G<uint32_t>(skeleton + kStands) = matrix;
    ThisCall(ctx, kSetPose, R32(R32(player + kPlayed) + kClip), {skeleton, uint32_t(GF(player + kFrame))});
    ThisCall(ctx, R32(R32(skeleton) + kUpdateSkeleton), skeleton, {});
    G<uint32_t>(skeleton + kStands) = stood;
    ctx.esp += 0x40;
    return ReadPose(skeleton);
}

ragdoll::Shape ShapeOf(uint32_t person) {
    ragdoll::Shape shape{};
    const uint32_t bones = R32(R32(Skeleton(person) + kMade) + kMadeBones);
    for (uint32_t i = 1; i < ragdoll::kBones; i++) shape[i] = Read(bones + i * kMadeBoneSize + kMadeAway);
    return shape;
}

bool HasOurBones(uint32_t person) {
    const uint32_t made = R32(Skeleton(person) + kMade);
    return made && G<uint16_t>(made + kMadeCount) == ragdoll::kBones;
}

// whether a car runs into someone who stands there
bool Hit(const Vec3& foot) {
    constexpr float kHeights[] = {0.5f, 0.9f, 1.3f}, kRadius = 0.2f, kSlowest = 1.2f;  // metres, and a second
    for (const Vehicle& v : g_vehicles) {
        const Vec3 to = foot - v.now.place;
        if (Dot(to, to) > 49) continue;
        const Vec3 speed = (v.now.place - v.before.place) * (1 / Seconds());
        if (Dot(speed, speed) < kSlowest * kSlowest) continue;
        for (float height : kHeights) {
            const auto touch = ragdoll::Touches(v, v.now, foot + Vec3{0, height, 0}, kRadius);
            if (touch.depth > 0) return true;
        }
    }
    return false;
}

void PutAt(X86Context& ctx, uint32_t person, const Vec3& place) {
    for (uint32_t c = 0; c < 3; c++)
        G<float>(person + kPlace + c * 4) = G<float>(person + kMatrix + 36 + c * 4) = place[c];
    ThisCall(ctx, kMoveCell, R32(kCells), {person + kInCell});
    ThisCall(ctx, kSetDetail, person, {});
}

void Begin(X86Context& ctx, uint32_t person, const Vec3* thrown) {
    const Pose pose = Animated(ctx, person);
    const Vec3 speed = Read(person + kMoved) * (1 / Seconds());
    Fall fall{.shape = ShapeOf(person), .shown = pose};
    fall.body.emplace(pose, fall.shape, thrown ? *thrown : Dot(speed, speed) < 64 ? speed : Vec3{});
    fall.ground.fill(GF(person + kPlace + 4));
    g_falls.insert_or_assign(person, std::move(fall));
}

void Move(X86Context& ctx, uint32_t person, Fall& fall) {
    ragdoll::Body& body = *fall.body;
    constexpr float kAbove = 0.6f, kBelow = 12, kWallNear = 0.45f, kWallKept = 1.5f, kSteep = 0.6f;
    for (size_t i = 0; body.Rest() == 0 && i < ragdoll::kPoints; i++) {
        const Vec3 at = body.Places()[i];
        const Vec3 from{at[0], std::max(at[1], fall.ground[i]) + kAbove, at[2]};
        const auto road = city_rays::Between(ctx, from, from - Vec3{0, kBelow, 0});
        fall.ground[i] = road ? road->place[1] : -1e6f;
    }
    const Vec3 middle = body.Middle(), speed = body.Speed();
    if (const float fast = std::sqrt(Dot(speed, speed)); fast > 0.3f) {
        const Vec3 ahead = speed * (Seconds() + kWallNear / fast);
        if (const auto hit = city_rays::Between(ctx, middle, middle + ahead);
            hit && std::abs(hit->normal[1]) < kSteep) {
            const float side = Dot(hit->normal, middle - hit->place) < 0 ? -1.0f : 1.0f;
            fall.wall = {{hit->place, hit->normal * side}};
        }
    }
    std::vector<ragdoll::Plane> walls;
    if (fall.wall) {
        const Vec3 to = middle - fall.wall->place;
        if (Dot(to, to) < kWallKept * kWallKept)
            walls.push_back(*fall.wall);
        else
            fall.wall.reset();
    }
    std::vector<Vehicle> vehicles;
    for (const Vehicle& v : g_vehicles) {
        const Vec3 to = middle - v.now.place;
        if (Dot(to, to) < 64) vehicles.push_back(v);
    }
    body.Step(Seconds(), fall.ground, walls, vehicles);
    fall.shown = body.Now();
    const float road = fall.ground[ragdoll::kWaist];
    fall.stands = {body.Middle()[0], road > -1e5f ? road : body.Middle()[1], body.Middle()[2]};
    PutAt(ctx, person, fall.stands);
}

// nobody gets up under a car, or before one that comes
bool Clear(const Vec3& place) {
    for (const Vehicle& v : g_vehicles) {
        const Vec3 to = place - v.now.place, speed = (v.now.place - v.before.place) * (1 / Seconds());
        const float far = std::sqrt(Dot(to, to));
        if (far < 3.2f || (far < 14 && Dot(speed, to) > 2 * far)) return false;
    }
    return true;
}

void TurnTo(uint32_t person, float angle) {
    const float c = std::cos(angle), s = std::sin(angle);
    for (uint32_t at : {kMatrix, kMatrix + 12, kMatrix + 24, kHeading}) {
        const Vec3 v = Read(person + at);
        G<float>(person + at) = v[0] * c + v[2] * s;
        G<float>(person + at + 8) = v[2] * c - v[0] * s;
    }
}

float Yaw(const Vec3& way) { return std::atan2(way[0], way[2]); }

// Whoever lies on their back sits up, and on their face props themselves on their hands; both then squat, which the game
// has an animation for, and stand up from there. They look to where their feet are in the first case, their head in the
// other.
void Rise(X86Context& ctx, uint32_t person, Fall& fall) {
    const uint32_t player = R32(person + kPlayer);
    const bool face_down = fall.body->FaceDown();
    const Vec3 hips = fall.shown.places[ragdoll::kPelvis], spine = fall.shown.places[ragdoll::kNeck] - hips;
    const float yaw = Yaw(face_down ? spine : spine * -1);
    fall.lay = fall.shown;
    if (face_down) {
        const uint32_t played = R32(player + kPlayed);
        G<uint32_t>(player + kPlayed) = ThisCall(ctx, kFind, R32(R32(person + kBody) + kAnimations), {kDive});
        G<float>(player + kFrame) = kPropsAt;
        const Pose props = Animated(ctx, person);
        G<uint32_t>(player + kPlayed) = played;
        const Vec3 from = props.places[ragdoll::kPelvis];
        const float half = (yaw - Yaw(props.places[ragdoll::kNeck] - from)) / 2;
        const Vec3 to{hips[0], fall.stands[1] + from[1] - GF(person + kPlace + 4), hips[2]};
        fall.props = ragdoll::Moved(props, {0, std::sin(half), 0, std::cos(half)}, from, to);
    }
    G<uint32_t>(person + kSequenceAt) = kIdle;
    ThisCall(ctx, kStart, person + kSequence, {kSquat, kNone, kRun});
    G<float>(player + kFrame) = kSquatsAt;
    TurnTo(person, yaw - Yaw(Read(person + kMatrix + 24)));
    constexpr float kAhead = 0.3f;  // metres to the feet that they come up on
    fall.stands = Vec3{hips[0], fall.stands[1], hips[2]} + Vec3{std::sin(yaw), 0, std::cos(yaw)} * kAhead;
    PutAt(ctx, person, fall.stands);
    for (uint32_t c = 0; c < 3; c++) G<float>(person + kTarget + c * 4) = fall.stands[c];
    fall.body.reset();
    fall.rises = 0;
}

constexpr float kProps = 0.6f, kSquats = 1.2f, kStandsUp = 2.15f;  // seconds until each

// the squat waits until they are in it
void KeepRising(uint32_t person, Fall& fall) {
    const uint32_t player = R32(person + kPlayer);
    fall.rises += Seconds();
    if (R32(R32(player + kPlayed) + kNumber) == kSquat) G<float>(player + kSpeed) = fall.rises < kSquats ? 0.0f : 1.0f;
}

// from lying to the animation, over what is between them
Pose Risen(const Fall& fall, const Pose& animation) {
    auto eased = [&](float from, float to) {
        const float t = std::clamp((fall.rises - from) / (to - from), 0.0f, 1.0f);
        return t * t * (3 - 2 * t);
    };
    Pose pose;
    if (!fall.props)
        pose = ragdoll::Between(fall.lay, animation, fall.shape, eased(0, kSquats));
    else if (fall.rises < kProps)
        pose = ragdoll::Between(fall.lay, *fall.props, fall.shape, eased(0, kProps));
    else
        pose = ragdoll::Between(*fall.props, animation, fall.shape, eased(kProps, kSquats + 0.1f));
    float low = 1;
    for (ragdoll::Bone bone : {ragdoll::kHead, ragdoll::kNeck, ragdoll::kPelvis, ragdoll::kKneeL, ragdoll::kKneeR,
                               ragdoll::kAnkleL, ragdoll::kAnkleR})
        low = std::min(low, pose.places[bone][1] - fall.stands[1]);
    constexpr float kLowest = 0.03f;  // metres of a joint over the road
    if (fall.rises < kSquats && low < kLowest)
        for (Vec3& place : pose.places) place[1] += kLowest - low;
    return pose;
}

void Update(X86Context& ctx, uint32_t people) {
    SeeVehicles();
    const uint32_t first = R32(people + kPeople), count = G<uint16_t>(people + kCount);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t person = R32(first + i * 4), flags = R32(person + kFlags);
        auto fall = g_falls.find(person);
        if (flags & (kWaits | kActs)) {
            if (fall != g_falls.end()) g_falls.erase(fall);
            continue;
        }
        if (fall == g_falls.end() || !fall->second.body) {
            const auto knock = g_knocked.find(person);
            const Vec3* const thrown = knock != g_knocked.end() ? &knock->second.velocity : nullptr;
            if ((thrown || (effects::g_people_falls && Hit(Read(person + kPlace)))) && HasOurBones(person)) {
                const Pose shown = fall != g_falls.end() ? fall->second.shown : Pose{};
                const bool again = fall != g_falls.end();
                Begin(ctx, person, thrown);
                if (again) g_falls.at(person).body.emplace(shown, g_falls.at(person).shape, thrown ? *thrown : Vec3{});
                if (thrown) g_knocked.erase(knock);
                fall = g_falls.find(person);
            }
        }
        if (fall == g_falls.end()) continue;
        Fall& f = fall->second;
        constexpr float kLies = 1.4f;  // seconds
        if (f.body) {
            Move(ctx, person, f);
            if (f.body->Rest() > kLies && Clear(f.body->Middle())) Rise(ctx, person, f);
        } else if (f.rises > kStandsUp) {
            G<float>(R32(person + kPlayer) + kSpeed) = 1;
            g_falls.erase(fall);
        } else {
            KeepRising(person, f);
        }
    }
}

}  // namespace

namespace people_falls {
std::vector<Person> All() {
    std::vector<Person> out;
    for (const uint32_t people : g_lists) {
        const uint32_t first = R32(people + kPeople), count = G<uint16_t>(people + kCount);
        for (uint32_t i = 0; first && i < count; i++) {
            const uint32_t person = R32(first + i * 4);
            if (!person || (R32(person + kFlags) & (kWaits | kActs))) continue;
            out.push_back({person, Read(person + kPlace), Read(person + kMatrix + 24)});
        }
    }
    return out;
}

void Knock(uint32_t person, const Vec3& velocity) { g_knocked.insert_or_assign(person, Knocked{velocity}); }

void Forget() { g_falls.clear(), g_were.clear(), g_vehicles.clear(), g_knocked.clear(), g_lists.clear(); }
}  // namespace people_falls

// An update of everybody who walks: thiscall(...)
X86_EXTERN_FUNC(__imp__sub_00226100);
X86_FUNC(sub_00226100) {
    const uint32_t people = ctx.ecx;
    const bool knocks = !g_knocked.empty() || !g_falls.empty();
    if (!g_lists.empty() && people == g_lists.front())
        std::erase_if(g_knocked, [](auto& knock) { return ++knock.second.rounds > 1; });
    if (effects::g_people_falls || knocks)
        Update(ctx, people);
    else if (!g_falls.empty())
        people_falls::Forget();
    if (std::ranges::find(g_lists, people) == g_lists.end()) g_lists.push_back(people);
    __imp__sub_00226100(ctx, base);
}

// One person's: thiscall(...). The game leaves those alone who have fallen
X86_EXTERN_FUNC(__imp__sub_002257B0);
X86_FUNC(sub_002257B0) {
    const auto fall = g_falls.find(ctx.ecx);
    const uint32_t person = ctx.ecx;
    if (fall != g_falls.end() && fall->second.body) return Return(ctx, 0, 5);
    __imp__sub_002257B0(ctx, base);
    if (fall != g_falls.end()) PutAt(ctx, person, fall->second.stands);  // it would walk on meanwhile
}

// A person is taken away, to be put somewhere else: thiscall()
X86_EXTERN_FUNC(__imp__sub_00223C00);
X86_FUNC(sub_00223C00) {
    g_falls.erase(ctx.ecx);
    __imp__sub_00223C00(ctx, base);
}

// Hook where a person's bones have been set for the picture, by the animation
void PersonPosed(X86Context& ctx, uint8_t*) {
    const uint32_t person = ctx.esi - kDrawn;
    const uint32_t skeleton = Skeleton(person);
    float ground = GF(person + kPlace + 4);
    if (const auto fall = g_falls.find(person); fall != g_falls.end()) {
        Fall& f = fall->second;
        if (!f.body) f.shown = Risen(f, ReadPose(skeleton));
        WritePose(skeleton, f.shown);
        ground = f.stands[1];
    }
    if (motion::Wanted() && HasOurBones(person))
        people_motion::Posed(person, R32(skeleton + kInWorld), ragdoll::kBones, ground);
}
