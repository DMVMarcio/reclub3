// The traffic of a city that several players drive in. The first of them to be there (party::Room::city_authority) runs
// the game's own and sends where each car is; for the others the game's AI and its spawning stand still, and the same
// cars are put where they come from. With nobody to send them, everyone has a traffic of its own. The pedestrians are
// always each computer's own. A car that a player runs into is that player's until it lies still: the crash is felt where
// it happens, and whoever runs the traffic is told of it (party_npcs::Knocks).
#include "game/net_npcs.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "common/frame_parts.h"
#include "common/party.h"
#include "common/party_npcs.h"
#include "core/log.h"
#include "game/menus.h"
#include "game/net_session.h"

using namespace net_session;
using menus::ThisCall;
using net_motion::DistanceSquared;
using net_motion::Finite;
using net_motion::Sample;
using net_motion::Vec3;

namespace {

// of a game config
constexpr uint32_t kPolice = 0x10A, kHasTraffic = 0x10B, kHasPeople = 0x10C, kHasArea = 0x10F;

// the traffic manager's
constexpr uint32_t kModels = 0x30, kModelCount = 0x34;
constexpr uint32_t kWantedNet = 0x78;  // int[2]: the cars it spawns up to in a network game, by kind of city
constexpr uint32_t kSlotCount = 0x12C, kSlots0 = 0x130, kSlotSize = 0x21C;
constexpr uint32_t kStopped = 0x144;

// a traffic car's
constexpr uint32_t kDrawn = 0x10;    // the part of it that is drawn
constexpr uint32_t kInLevel = 0x2C;  // uint16: its number in the physics' world, 0xFFFF for none
constexpr uint32_t kPlace = 0x34, kPlaceBefore = 0x74;
constexpr uint32_t kKeptA = 0xA8, kKeptB = 0xAD;  // what holds it from being taken away
constexpr uint32_t kParked = 0xC4;
constexpr uint32_t kRoadPos = 0xC8, kAhead = 0xD4, kSpeed = 0xE0;
constexpr uint32_t kChassis = 0xEC;  // what leans on the springs
constexpr uint32_t kLane = 0xFC;
constexpr uint32_t kModel = 0x138, kHit = 0x13C;  // a phCollider while it is thrown about, 0 while it drives
constexpr uint32_t kMotion = 0x10, kVelocity = 0x44, kSpin = 0x50;  // of a phCollider, and of that
constexpr uint32_t kWheels = 0x140;                                 // uint16: how far round, 128 to a turn
constexpr uint32_t kPool = 0x5C;         // of the model: its free cars, {array, uint16 count, uint16 room}
constexpr uint32_t kWheelTurns = 0x278;  // of the model: those of them in a metre
constexpr uint32_t kLamps = 0x146;
constexpr uint32_t kColour = 0x16C, kPaint = 0x16E;

constexpr uint32_t kSpawn = 0x6AE40;         // thiscall(slot or -1, model, lane, 0.0f along it, colour) on the manager
constexpr uint32_t kSetDetail = 0x71BA0;     // thiscall() on a car
constexpr uint32_t kDespawn = 0x79AB0;       // thiscall() on a car
constexpr uint32_t kUpdateHit = 0x79BB0;     // thiscall(seconds) on a car
constexpr uint32_t kThrow = 0x734E0;         // thiscall() on a car: from now on it is thrown about
constexpr uint32_t kSettle = 0x794D0;        // thiscall() on a car: no longer
constexpr uint32_t kPutCollider = 0x2A35A0;  // thiscall(matrix) on a phCollider
constexpr uint32_t kSetVelocity = 0x3432B0, kSetSpin = 0x343300;  // thiscall(vector) on a phInertialCS
constexpr uint32_t kLevel = 0x5580F0,
                   kMoved = 0x20;    // the physics' world; of its vtable, thiscall(number): it has moved
constexpr uint32_t kLean = 0x76980;  // thiscall() on a car: its chassis after it has moved
constexpr uint32_t kCells = 0x5587D8, kMoveCell = 0x2B74B0;  // thiscall(car): where in the city it is

constexpr uint32_t kLanes = 0x3C, kLaneCount = 0x38, kLaneSize = 20, kLaneFlags = 0x12;  // of the roads

constexpr unsigned kLanesTried = 4, kSpawnsAFrame = 6;
constexpr double kGone = 0.25;      // seconds without a car in the snapshots
constexpr double kSilence = 3;      // seconds without any, after which everyone goes on alone
constexpr double kUntold = 0.6;     // seconds a car that somebody else hit goes its own way until word of it comes
constexpr double kLeftThere = 1.5;  // seconds that one hit here waits to be known to lie where it does
constexpr float kSamePlace = 1;     // metres
constexpr float kHeed = 0.35f;      // how much of the way to what is told each time
constexpr double kRetry = 0.5;      // seconds before a car that found no place is tried again

enum class Role { Alone, Gives, Takes };
Role g_role = Role::Alone;

uint32_t g_manager = 0;  // the one all below is about
uint32_t g_epoch = 0;

struct Seen {  // of a car that is sent, the last time
    bool there = false;
    uint8_t model = 0, life = 0;
    double when = 0;
    Vec3 pos{}, vel{};
};
std::array<Seen, party_npcs::kMaxTrafficSlots> g_seen{};

struct Copy {  // of a car that somebody else runs
    net_motion::Track track;
    net_motion::Glide glide;
    party_npcs::TrafficCar last;
    double heard = 0, retry = 0;
    int slot = -1;  // here, -1 for none
    uint8_t model = 0;
    float wheels = 0;
    double hit = 0, rested = 0;  // when
    bool mine = false;           // it was the player here who hit it
};
std::array<Copy, party_npcs::kMaxTrafficSlots> g_copies{};
net_motion::Clock g_clock{0.065, 0.220};
net_motion::Playhead g_playhead;
double g_heard = 0;  // the last snapshot of this city
double g_shown = 0;  // the last frame
uint16_t g_good_lane = 0;

// The other players' are asked for in every city, and in a race that has any
bool Wanted() {
    if (!Online() || !party::g_shared_traffic || party::Now().members < 2) return false;
    return OpenCity() || party::GetRaceSettings().traffic != 0;
}

uint32_t CarAt(uint32_t manager, uint32_t slot) { return R32(manager + kSlots0) + slot * kSlotSize; }
uint32_t Slots(uint32_t manager) {
    return R32(manager + kSlots0) ? std::min<uint32_t>(G<uint16_t>(manager + kSlotCount), party_npcs::kMaxTrafficSlots)
                                  : 0;
}

// drawn, as the game asks it at 0x92D20, or driving where nobody looks
bool There(uint32_t car) {
    if (!R32(car + kModel)) return false;
    const uint32_t drawn = car + kDrawn, list = R32(drawn + 0x10);
    if (list && (R32(drawn + 4) || R32(drawn + 8) || R32(list + 0x1C) == drawn)) return true;
    return G<uint16_t>(car + kInLevel) != 0xFFFF &&
           (R32(car + kLane) || R32(car + kParked) == 1 || R32(car + kChassis));
}

void CountCars(uint32_t manager) {
    uint32_t cars = 0;
    for (uint32_t i = 0; i < Slots(manager); i++) cars += There(CarAt(manager, i));
    frame_parts::g_counts[frame_parts::kTrafficCars] = cars;
}

int ModelOf(uint32_t manager, uint32_t car) {
    const uint32_t models = R32(manager + kModels), count = std::min<uint32_t>(G<uint16_t>(manager + kModelCount), 255);
    for (uint32_t i = 0; models && i < count; i++)
        if (R32(models + i * 4) == R32(car + kModel)) return int(i);
    return -1;
}

uint16_t LaneOf(uint32_t car) {
    const uint32_t roads = R32(kRoadGraph), first = roads ? R32(roads + kLanes) : 0, lane = R32(car + kLane);
    return first && lane >= first ? uint16_t((lane - first) / kLaneSize) : uint16_t(0);
}

// 0x71F65: the game puts no car on a lane with one of these flags
bool Takes(uint32_t lane) {
    const uint32_t roads = R32(kRoadGraph), first = roads ? R32(roads + kLanes) : 0;
    return first && lane < G<uint16_t>(roads + kLaneCount) &&
           !(G<uint8_t>(first + lane * kLaneSize + kLaneFlags) & 0x22);
}

// Waits in its model's list of those that can be made. It keeps its model there
bool Free(uint32_t car) {
    const uint32_t pool = R32(R32(car + kModel) + kPool), cars = pool ? R32(pool) : 0;
    for (uint32_t i = 0; cars && i < G<uint16_t>(pool + 4); i++)
        if (R32(cars + i * 4) == car) return true;
    return false;
}

// A free one must not go again: the game would write it into the list twice, and in the end past the list's memory
void Remove(X86Context& ctx, uint32_t car) {
    if (!R32(car + kModel) || Free(car)) return;
    W32(car + kParked, 0);
    G<uint8_t>(car + kKeptB) = 0;
    W32(car + kKeptA, 0);
    ThisCall(ctx, kDespawn, car, {});
}

void RemoveAll(X86Context& ctx, uint32_t manager) {
    for (uint32_t i = 0; i < Slots(manager); i++)
        if (There(CarAt(manager, i))) Remove(ctx, CarAt(manager, i));
    g_copies = {};
}

Sample Standing(uint32_t car) {
    const net_motion::Pose place = ReadPose(car + kPlace);
    Sample at{.pos = place.pos, .turn = Turn(place)};
    if (const uint32_t body = R32(car + kHit))
        if (const uint32_t motion = R32(body + kMotion)) {
            at.vel = ReadVec(motion + kVelocity);
            at.spin = ReadVec(motion + kSpin);
        }
    return at;
}

// What the game does at 0x78AB5 once it has moved one. Without it everyone drives through the car where it is seen, and
// into it where it is not.
void TellLevel(X86Context& ctx, uint32_t car) {
    const uint32_t level = R32(kLevel), number = G<uint16_t>(car + kInLevel);
    if (level && number != 0xFFFF) ThisCall(ctx, R32(R32(level) + kMoved), level, {number});
    if (const uint32_t cells = R32(kCells)) ThisCall(ctx, kMoveCell, cells, {car});
}

// Puts one that is thrown about, with its speed
void PutBody(X86Context& ctx, uint32_t body, const Sample& at) {
    GuestMatrix matrix(ctx, net_motion::At(at.pos, at.turn));
    ThisCall(ctx, kPutCollider, body, {matrix.Address()});
    if (const uint32_t motion = R32(body + kMotion)) {
        GuestMatrix vectors(ctx, {.right = at.vel, .up = at.spin});
        ThisCall(ctx, kSetVelocity, motion, {vectors.Address()});
        ThisCall(ctx, kSetSpin, motion, {vectors.Address() + 12});
    }
}

bool PlayerHereIsNearest(const Vec3& pos) {
    unsigned nearest = kSlots;
    float least = 1e30f;
    for (unsigned i = 0; i < kSlots; i++) {
        const uint32_t player = Player(i), matrix = player ? CarMatrix(player) : 0;
        if (!matrix) continue;
        if (const float far = DistanceSquared(ReadPose(matrix).pos, pos); far < least) least = far, nearest = i;
    }
    return nearest == LocalSlot();
}

// The crashes that others have had with the cars of this computer
void Heed(X86Context& ctx, uint32_t manager, uint8_t city) {
    for (const party_npcs::Knocks& knocks : party_npcs::TakeKnocks()) {
        if (knocks.city != city || knocks.epoch != g_epoch) continue;
        for (const party_npcs::Knocked& told : knocks.cars) {
            const uint32_t car = told.slot < Slots(manager) ? CarAt(manager, told.slot) : 0;
            if (!car || !There(car) || G<uint16_t>(car + kInLevel) == 0xFFFF) continue;
            const Sample here = Standing(car);
            const float off = DistanceSquared(here.pos, told.at.pos);
            if (off > 50 * 50) continue;  // the slot has another car by now
            if (!R32(car + kHit)) {
                if ((told.at.flags & 1) && off < kSamePlace * kSamePlace) continue;  // it lies here as well
                ThisCall(ctx, kThrow, car, {});
                LOGI("net_npcs: car %u was hit by P%u", unsigned(told.slot), unsigned(knocks.from) + 1);
            }
            if (const uint32_t body = R32(car + kHit))
                PutBody(ctx, body, off > 9 || (told.at.flags & 1) ? told.at : Toward(here, told.at, kHeed));
        }
    }
}

void Forget() {
    g_role = Role::Alone;
    g_manager = g_epoch = 0;
    g_seen = {};
    g_copies = {};
    g_clock.Reset();
    g_playhead.Reset();
    g_heard = g_shown = 0;
    party_npcs::ForgetTraffic();
}

void Give(uint32_t manager, uint8_t city) {
    if (!g_epoch) {
        g_epoch = net_motion::NewEpoch();
        LOGI("net_npcs: sending the traffic of city %u (%u slots)", unsigned(city), Slots(manager));
    }
    const double now = net_motion::Now();
    std::vector<party_npcs::TrafficCar> cars;
    for (uint32_t i = 0; i < Slots(manager); i++) {
        const uint32_t car = CarAt(manager, i);
        Seen& seen = g_seen[i];
        const int model = There(car) ? ModelOf(manager, car) : -1;
        const net_motion::Pose place = model < 0 ? net_motion::Pose{} : ReadPose(car + kPlace);
        const float speed = model < 0 ? 0 : G<float>(car + kSpeed);
        const Vec3 ahead = model < 0 ? Vec3{} : ReadVec(car + kAhead);
        Sample at{.pos = place.pos,
                  .vel = {ahead[0] * speed, ahead[1] * speed, ahead[2] * speed},
                  .turn = Turn(place),
                  .speed = speed,
                  .flags = uint8_t(model >= 0 && R32(car + kHit) ? 1 : 0)};
        if (model < 0 || !Finite(at)) {
            if (seen.there) seen.life++;
            seen.there = false;
            continue;
        }
        // a hit throws it another way than its nose points, so what it moved is asked rather than its speed
        const double passed = now - seen.when;
        if (seen.there && (seen.model != model || DistanceSquared(seen.pos, at.pos) > 15 * 15)) {
            seen.life++;
        } else if (seen.there && passed > 0.004 && passed < 0.25) {
            for (size_t k = 0; k < 3; k++)
                at.vel[k] = seen.vel[k] + (float((at.pos[k] - seen.pos[k]) / passed) - seen.vel[k]) * 0.55f;
        }
        at.life = seen.life;
        seen = {true, uint8_t(model), seen.life, now, at.pos, at.vel};
        cars.push_back({.slot = uint8_t(i),
                        .model = uint8_t(model),
                        .paint = uint8_t((G<uint8_t>(car + kColour) & 15) | (G<uint8_t>(car + kPaint) & 15) << 4),
                        .lamps = G<uint8_t>(car + kLamps),
                        .lane = LaneOf(car),
                        .at = at});
    }
    // more than fit: those nearest to a player
    if (const size_t most = std::clamp<size_t>(party::g_traffic_cap, 1, party_npcs::kMaxTraffic); cars.size() > most) {
        const party::Room room = party::Snapshot();
        const auto far = [&](const party_npcs::TrafficCar& car) {
            float nearest = 1e30f;
            for (const party::Member& m : room.members)
                if (m.presence != party::Presence::Empty && m.city == city)
                    nearest = std::min(nearest, DistanceSquared(m.pos, car.at.pos));
            return nearest;
        };
        std::ranges::nth_element(cars, cars.begin() + ptrdiff_t(most), {}, far);
        cars.resize(most);
    }
    party_npcs::SendTraffic(g_epoch, city, cars);
}

// Makes the car here. Any lane does, for it is put in its place at once; its own first, as it knows its lights
int Spawn(X86Context& ctx, uint32_t manager, uint32_t slot, const party_npcs::TrafficCar& car) {
    if (car.model >= G<uint16_t>(manager + kModelCount)) return -1;
    std::array<uint32_t, kLanesTried> lanes{};
    size_t count = 0;
    for (uint32_t lane : {uint32_t(car.lane), uint32_t(g_good_lane)})
        if (Takes(lane)) lanes[count++] = lane;
    for (uint32_t lane = 0; lane < 256 && count < lanes.size(); lane++)
        if (Takes(lane)) lanes[count++] = lane;
    for (uint32_t at : {slot, 0xFFFFFFFFu}) {
        for (size_t i = 0; i < count; i++) {
            const int made = int(ThisCall(ctx, kSpawn, manager, {at, car.model, lanes[i], 0, car.paint & 15u}));
            if (made < 0 || uint32_t(made) >= Slots(manager)) continue;
            g_good_lane = uint16_t(lanes[i]);
            G<uint8_t>(CarAt(manager, uint32_t(made)) + kPaint) = uint8_t(car.paint >> 4);
            return made;
        }
    }
    LOG_FIRST(8, "net_npcs: no room for a car of model %u", unsigned(car.model));
    return -1;
}

void Listen(X86Context& ctx, uint32_t manager, uint8_t city, double now) {
    for (const party_npcs::Traffic& snapshot : party_npcs::TakeTraffic()) {
        if (snapshot.city != city) continue;
        if (snapshot.epoch != g_epoch) {
            RemoveAll(ctx, manager);
            g_clock.Reset();
            g_playhead.Reset();
            g_epoch = snapshot.epoch;
            LOGI("net_npcs: taking the traffic of city %u (%zu cars)", unsigned(city), snapshot.cars.size());
        }
        if (!g_clock.Take(snapshot.seq, snapshot.sent_ms, snapshot.received_ms)) continue;
        g_heard = now;
        for (const party_npcs::TrafficCar& car : snapshot.cars) {
            Copy& copy = g_copies[car.slot];
            copy.track.Add(car.at);
            copy.last = car;
            copy.heard = now;
        }
    }
}

// Whether the car is left to the game's physics for now, after a hit on this computer
bool ThrownHere(Copy& copy, uint32_t car, const Sample& told, double now, std::vector<party_npcs::Knocked>& knocked) {
    const bool body = R32(car + kHit) != 0;
    Sample here = Standing(car);
    if (body && !copy.hit) {
        copy.hit = now;
        copy.mine = PlayerHereIsNearest(here.pos);
    } else if (!body && copy.hit) {
        copy.hit = 0;
        copy.rested = now;
    }
    const bool still = !body && copy.mine;
    if (still && (now - copy.rested > kLeftThere || DistanceSquared(here.pos, told.pos) < kSamePlace * kSamePlace))
        copy.mine = false;
    if (copy.mine) {
        here.flags = still ? 1 : 0;
        knocked.push_back({copy.last.slot, here});
    }
    if (!copy.mine && !(body && !(told.flags & 1) && now - copy.hit < kUntold)) return false;
    here.life = told.life;
    copy.glide.Hold(here);
    return true;
}

void Take(X86Context& ctx, uint32_t manager, uint8_t city, double now) {
    const double shown = g_playhead.Next(g_clock, now);
    const float passed = float(std::clamp(now - g_shown, 0.0, 0.1));
    g_shown = now;
    for (Copy& copy : g_copies) {
        const bool gone = !copy.track.Empty() && g_heard - copy.heard > kGone;
        if (copy.slot >= 0 && (gone || copy.model != copy.last.model)) {
            Remove(ctx, CarAt(manager, uint32_t(copy.slot)));
            copy.slot = -1;
        }
        if (gone) copy.track.Clear(), copy.glide.Reset();
    }
    unsigned spawns = 0;
    std::vector<party_npcs::Knocked> knocked;
    for (uint32_t i = 0; i < g_copies.size(); i++) {
        Copy& copy = g_copies[i];
        if (copy.track.Empty()) continue;
        if (copy.slot >= 0 && !There(CarAt(manager, uint32_t(copy.slot)))) copy.slot = -1;
        if (copy.slot < 0) {
            if (now < copy.retry || spawns++ >= kSpawnsAFrame) continue;
            copy.slot = Spawn(ctx, manager, i, copy.last);
            copy.model = copy.last.model;
            copy.retry = now + kRetry;
            if (copy.slot < 0) continue;
            copy.hit = copy.rested = 0;
            copy.mine = false;
        }
        const uint32_t car = CarAt(manager, uint32_t(copy.slot));
        const Sample told = copy.track.Shown(shown);
        if (ThrownHere(copy, car, told, now, knocked)) {
            ThisCall(ctx, kSetDetail, car, {});
            continue;
        }
        const Sample at = copy.glide.Next(told, passed);
        if (R32(car + kHit)) {
            if (at.flags & 1) {
                PutBody(ctx, R32(car + kHit), at);
                G<uint8_t>(car + kLamps) = copy.last.lamps;
                ThisCall(ctx, kSetDetail, car, {});
                continue;
            }
            ThisCall(ctx, kSettle, car, {});  // it drives on, or never was hit where it is run
            copy.hit = 0;
        }
        const net_motion::Pose place = net_motion::At(at.pos, at.turn);
        WritePose(car + kPlaceBefore, ReadPose(car + kPlace));
        WritePose(car + kPlace, place);
        WriteVec(car + kRoadPos, place.pos);
        WriteVec(car + kAhead, {-place.back[0], -place.back[1], -place.back[2]});
        G<float>(car + kSpeed) = at.speed;
        copy.wheels = std::fmod(copy.wheels + at.speed * passed * G<float>(R32(car + kModel) + kWheelTurns), 128.0f);
        G<uint16_t>(car + kWheels) = uint16_t(int(copy.wheels) & 127);
        G<uint8_t>(car + kLamps) = copy.last.lamps;
        if (R32(car + kChassis)) ThisCall(ctx, kLean, car, {});
        TellLevel(ctx, car);
        ThisCall(ctx, kSetDetail, car, {});
    }
    party_npcs::SendKnocks(g_epoch, city, knocked);
}

Role RoleIn(uint8_t city, double now) {
    if (!Wanted()) return Role::Alone;
    const party::Standing standing = party::Now();
    if (standing.authority == standing.local) return Role::Gives;
    if (standing.authority == party::kNoSlot || standing.authority_city != city) return Role::Alone;
    return now - g_heard < kSilence ? Role::Takes : Role::Alone;
}

}  // namespace

// Hook at 0x29C99 (on_true = 0x29CA3): a network city gets its traffic and pedestrians
bool AllowMultiplayerPedestrians(X86Context& ctx, uint8_t*) {
    if (!Online() || !party::g_shared_traffic) return false;
    const uint32_t config = R32(kGameConfig);
    G<uint8_t>(config + kPolice) = 1;
    if (OpenCity() || party::GetRaceSettings().traffic) G<uint8_t>(config + kHasTraffic) = 1;
    G<uint8_t>(config + kHasPeople) = 1;
    G<uint8_t>(config + kHasArea) = 1;
    LoadRoads(ctx);  // 0x83767 reads them with the city's traffic, and 0x29D31 leaves them out in a network game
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
    const int32_t count = cfg ? int32_t(R32(cfg + kMaxPlayers)) : 0;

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
        const uint32_t root = R32(kPlayers);
        const uint32_t cfg = R32(kGameConfig);
        const uint32_t local = (cfg && G<uint8_t>(cfg + kIsNetwork)) ? R32(cfg + kLocalSlot) : 0;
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
    const uint32_t root = R32(kPlayers);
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
    if (Online() && party::g_shared_traffic) {
        G<uint8_t>(R32(kGameConfig) + kHasPeople) = 1;
        G<uint8_t>(R32(kGameConfig) + kHasArea) = 1;
    }
    __imp__sub_00223310(ctx, base);
}

namespace {
uint32_t TrafficSlots() { return std::clamp<uint32_t>(party::g_traffic_cap, 4, party_npcs::kMaxTraffic); }
}  // namespace

// The traffic's array: thiscall(count). A network city asks for none
X86_EXTERN_FUNC(__imp__sub_0006D8B0);
X86_FUNC(sub_0006D8B0) {
    if (Online() && party::g_shared_traffic && !R32(ctx.esp + 4)) W32(ctx.esp + 4, TrafficSlots());
    __imp__sub_0006D8B0(ctx, base);
}

// The city's traffic as it loads: thiscall()
X86_EXTERN_FUNC(__imp__sub_001CDB30);
X86_FUNC(sub_001CDB30) {
    constexpr uint32_t kCount = 0x788;
    if (Online() && party::g_shared_traffic && ctx.ecx && !G<uint16_t>(ctx.ecx + kCount) &&
        (OpenCity() || party::GetRaceSettings().traffic))
        G<uint16_t>(ctx.ecx + kCount) = uint16_t(TrafficSlots());
    __imp__sub_001CDB30(ctx, base);
}

// One traffic car's step: thiscall(car, seconds)
X86_EXTERN_FUNC(__imp__sub_00080D10);
X86_FUNC(sub_00080D10) {
    if (g_role != Role::Takes) return __imp__sub_00080D10(ctx, base);
    const uint32_t car = R32(ctx.esp + 4), seconds = R32(ctx.esp + 8);
    if (car && R32(car + kHit)) {
        ThisCall(ctx, kUpdateHit, car, {seconds});
        if (const uint32_t cells = R32(kCells)) ThisCall(ctx, kMoveCell, cells, {car});
    }
    Return(ctx, 0, 2);
}

// The traffic manager's frame, where it also makes new cars while there are fewer than it wants: thiscall()
X86_EXTERN_FUNC(__imp__sub_0006CC90);
X86_FUNC(sub_0006CC90) {
    cost::Scope scope(cost::kTitle, frame_parts::kTraffic);
    const uint32_t manager = ctx.ecx;
    const uint8_t city = City();
    if (manager && cost::g_on) CountCars(manager);
    if (!manager || !Online() || !party::g_shared_traffic || city == party::kNoCity)
        return __imp__sub_0006CC90(ctx, base);
    if (manager != g_manager) {
        Forget();
        g_manager = manager;
    }
    const double now = net_motion::Now();
    const party::Standing standing = party::Now();
    if (Wanted() && standing.authority != standing.local) Listen(ctx, manager, city, now);
    const Role role = RoleIn(city, now);
    if (role != g_role) {
        LOGR("net_npcs: traffic role %d -> %d", int(g_role), int(role));
        // those of somebody else stand where no AI has put them, and it could not go on from there
        if (g_role == Role::Takes) RemoveAll(ctx, manager);
        if (role == Role::Gives) g_epoch = 0;
        g_role = role;
    }
    const uint32_t wanted = role == Role::Takes ? 0 : TrafficSlots();
    G<uint8_t>(manager + kStopped) = 0;
    W32(manager + kWantedNet, wanted);
    W32(manager + kWantedNet + 4, wanted);
    // The console has only the session's host make traffic. Here whoever has it does: for this frame, the host
    const uint32_t session = R32(kNetManager), host = session ? R32(session + kHostSlot) : 0;
    if (session && role != Role::Takes) W32(session + kHostSlot, R32(session + kOwnSlot));
    __imp__sub_0006CC90(ctx, base);
    if (session) W32(session + kHostSlot, host);
    if (role == Role::Gives) {
        Heed(ctx, manager, city);
        Give(manager, city);
    }
    if (role == Role::Takes) Take(ctx, manager, city, now);
}

namespace net_npcs {

void Tick(uint32_t stage) {
    party_npcs::Pump();
    if (stage != kCityStage && g_manager) Forget();
}

}  // namespace net_npcs
