// The cars of the other players and the rivals. A player's goes to the game's own network driver, which steers the car
// towards what it is told and so keeps its physics; the rivals are driven by the room's host alone and are put, with
// their speed, where they come from.
#include "game/net_cars.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

#include "common/party.h"
#include "common/party_npcs.h"
#include "core/log.h"
#include "game/city_parts.h"
#include "game/menus.h"
#include "game/net_session.h"

using namespace net_session;
using menus::ThisCall;
using net_motion::DistanceSquared;
using net_motion::Dot;
using net_motion::Finite;
using net_motion::Pose;
using net_motion::Sample;
using net_motion::Vec3;

namespace {

// a rival is a racer, as a player is, with its driver before it
constexpr uint32_t kRivalManager = 0x534074;  // +0 how many, +8 the first
constexpr uint32_t kRivalSize = 0x43C, kRacer = 0xC;
constexpr uint32_t kRace = 0x533E24, kRaceRivals = 0x18;  // [+4]: the race's own record, and how many it asks for

constexpr uint32_t kCar = 0x14;  // of a racer
constexpr uint32_t kSim = 8, kModel = 0xC, kBody = 0x1C;
constexpr uint32_t kMatrix = 0x10, kModelShown = 0x12D;
constexpr uint32_t kCollider = 0x68, kSpeed = 0xB0, kWheels = 0xD8, kHolds = 0x15C;  // of the car's physics
constexpr uint32_t kColliderBody = 4, kColliderMotion = 0x10, kVelocity = 0x44, kSpin = 0x50;
constexpr uint32_t kWheelRadius = 0x100, kWheelAngle = 0x17C;

// of a player: where the network says it is, which 0x2C0540 drives it towards
constexpr uint32_t kPlayerCount = 0x28, kPlayerSlot = 0x5C;
constexpr uint32_t kToldPlace = 0x90, kToldVelocity = 0xAC, kTold = 0xBC;

constexpr uint32_t kGetPlayer = 0x2BD910;                         // thiscall(index) on [kPlayers]
constexpr uint32_t kPackPlace = 0x8B970;                          // thiscall(matrix) on kToldPlace
constexpr uint32_t kPutCollider = 0x2A35A0;                       // thiscall(matrix) on a phCollider
constexpr uint32_t kSetHolds = 0x120EE0;                          // thiscall(flags) on the physics
constexpr uint32_t kSetVelocity = 0x3432B0, kSetSpin = 0x343300;  // thiscall(vector) on a phInertialCS

constexpr float kFastest = 140;  // metres a second no car reaches
constexpr float kJump = 15;      // metres in one frame: it was put somewhere else
// seconds without the host's rivals after which this computer drives them on: the host may only have a slow moment, or
// be out of the race
constexpr double kPatience = 10, kGoodbye = 1.5;
constexpr uint8_t kHeld = 1;                                 // of a sample's flags: it waits for the start
constexpr double kLeastBehind = 0.055, kMostBehind = 0.200;  // seconds that the others are shown late

struct Remote {
    net_motion::Track track;
    net_motion::Clock clock{kLeastBehind, kMostBehind};
    net_motion::Playhead shown;
};
std::array<Remote, party_npcs::kMaxPlayers> g_players{};

uint32_t g_manager = 0, g_count = 0;  // the rivals all below is about
uint32_t g_epoch = 0;
struct Seen {
    bool there = false;
    Vec3 pos{};
    uint8_t life = 0;
};
std::array<Seen, party_npcs::kMaxBots> g_seen{};
struct Rival {
    net_motion::Track track;
    net_motion::Glide glide;
};
std::array<Rival, party_npcs::kMaxBots> g_rivals{};
net_motion::Clock g_clock{kLeastBehind, kMostBehind};
net_motion::Playhead g_playhead;
double g_heard = 0, g_shown = 0, g_asked = 0;
bool g_own = false;  // the rivals of a guest are driven here

struct Parts {
    uint32_t sim = 0, body = 0;
};
Parts PartsOf(uint32_t racer) {
    const uint32_t car = city_parts::Filled(racer) ? R32(racer + kCar) : 0;
    if (!city_parts::Filled(car)) return {};
    return {R32(car + kSim), R32(car + kBody)};
}

uint32_t MotionOf(uint32_t sim) {
    const uint32_t collider = sim ? R32(sim + kCollider) : 0, motion = collider ? R32(collider + kColliderMotion) : 0;
    return motion && R32(motion) ? motion : 0;
}

void ForgetRivals() {
    g_manager = g_count = g_epoch = 0;
    g_seen = {};
    g_rivals = {};
    g_clock.Reset();
    g_playhead.Reset();
    g_heard = g_shown = g_asked = 0;
    g_own = false;
}

void SyncPlayers(X86Context& ctx, double now) {
    const uint32_t players = R32(kPlayers);
    if (!players) return;
    const uint32_t local = LocalSlot(), count = std::min(R32(players + kPlayerCount), kSlots);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t player = ThisCall(ctx, kGetPlayer, players, {i});
        const Parts parts = PartsOf(player);
        const uint32_t slot = player ? R32(player + kPlayerSlot) : kSlots;
        if (!parts.body || slot >= kSlots) continue;
        if (slot == local) {
            const uint32_t motion = MotionOf(parts.sim);
            Vec3 vel = motion ? ReadVec(motion + kVelocity) : Vec3{};
            if (!Finite(vel) || Dot(vel, vel) > kFastest * kFastest) vel = {};
            const Pose pose = ReadPose(parts.body + kMatrix);
            if (Finite(pose.pos)) party_npcs::SendPlayer(uint8_t(slot), pose, vel);
            continue;
        }
        Remote& remote = g_players[slot];
        party_npcs::PlayerCar told;
        if (!party_npcs::LatestPlayer(uint8_t(slot), told)) {  // the game's own packets do, slower
            remote = {};
            continue;
        }
        if (remote.clock.Take(told.seq, told.sent_ms, told.received_ms))
            remote.track.Add(
                {.sent = told.sent_ms * 0.001, .pos = told.pose.pos, .vel = told.vel, .turn = Turn(told.pose)});
        if (remote.track.Empty()) continue;
        const Sample at = remote.track.Shown(remote.shown.Next(remote.clock, now));
        GuestMatrix matrix(ctx, net_motion::At(at.pos, at.turn));
        ThisCall(ctx, kPackPlace, player + kToldPlace, {matrix.Address()});
        WriteVec(player + kToldVelocity, at.vel);
        G<uint8_t>(player + kTold) = 1;
    }
}

void SendRivals(uint32_t first, uint8_t city) {
    if (!g_epoch) g_epoch = net_motion::NewEpoch();
    std::vector<party_npcs::Bot> bots;
    for (uint32_t i = 0; i < g_count; i++) {
        const Parts parts = PartsOf(first + i * kRivalSize + kRacer);
        if (!parts.body) continue;
        const Pose pose = ReadPose(parts.body + kMatrix);
        Sample at{.pos = pose.pos, .turn = Turn(pose)};
        if (const uint32_t motion = MotionOf(parts.sim)) {
            at.vel = ReadVec(motion + kVelocity);
            at.spin = ReadVec(motion + kSpin);
        }
        if (parts.sim) {
            at.speed = G<float>(parts.sim + kSpeed);
            at.flags = R32(parts.sim + kHolds) & 1 ? kHeld : 0;
        }
        if (!Finite(at)) continue;
        Seen& seen = g_seen[i];
        if (seen.there && DistanceSquared(seen.pos, at.pos) > kJump * kJump) seen.life++;
        seen.there = true;
        seen.pos = at.pos;
        at.life = seen.life;
        bots.push_back({uint8_t(i), at});
    }
    party_npcs::SendBots(g_epoch, city, bots);
}

void ListenRivals(uint8_t city, double now) {
    for (const party_npcs::Bots& snapshot : party_npcs::TakeBots()) {
        if (snapshot.city != city) continue;
        if (snapshot.epoch != g_epoch) {
            g_rivals = {};
            g_clock.Reset();
            g_playhead.Reset();
            g_epoch = snapshot.epoch;
            LOGR("net_cars: taking the host's %zu rivals", snapshot.bots.size());
        }
        if (!g_clock.Take(snapshot.seq, snapshot.sent_ms, snapshot.received_ms)) continue;
        g_heard = now;
        for (const party_npcs::Bot& bot : snapshot.bots) g_rivals[bot.index].track.Add(bot.at);
    }
}

void PutRivals(X86Context& ctx, uint32_t first, double now) {
    const float passed = float(std::clamp(now - g_shown, 0.0, 0.05));
    g_shown = now;
    if (!g_clock.Known()) return;
    const double shown = g_playhead.Next(g_clock, now);
    for (uint32_t i = 0; i < g_count; i++) {
        const auto [sim, body] = PartsOf(first + i * kRivalSize + kRacer);
        if (!body || g_rivals[i].track.Empty()) continue;
        const Sample at = g_rivals[i].glide.Next(g_rivals[i].track.Shown(shown), passed);
        const Pose pose = net_motion::At(at.pos, at.turn);
        const uint32_t collider = sim ? R32(sim + kCollider) : 0;
        if (collider && R32(collider + kColliderBody) == body && R32(collider)) {
            GuestMatrix matrix(ctx, pose);  // moves what it bumps into along with it
            ThisCall(ctx, kPutCollider, collider, {matrix.Address()});
        } else {
            WritePose(body + kMatrix, pose);
        }
        if (!sim) continue;
        if (const uint32_t motion = MotionOf(sim)) {  // for the blows it gives, its engine's sound and its smoke
            GuestMatrix vectors(ctx, {.right = at.vel, .up = at.spin});
            ThisCall(ctx, kSetVelocity, motion, {vectors.Address()});
            ThisCall(ctx, kSetSpin, motion, {vectors.Address() + 12});
        }
        G<float>(sim + kSpeed) = at.speed;
        const uint32_t holds = R32(sim + kHolds);
        if (at.flags & kHeld) {
            if (!(holds & 1)) ThisCall(ctx, kSetHolds, sim, {1});
        } else if (holds == 1) {
            ThisCall(ctx, kSetHolds, sim, {0});
        }
        const float ahead = -Dot(at.vel, pose.back);
        for (uint32_t w = 0; w < 4; w++) {
            const uint32_t wheel = R32(sim + kWheels + w * 4);
            const float radius = wheel ? G<float>(wheel + kWheelRadius) : 0;
            if (radius < 0.1f || radius > 1.5f) continue;
            const float angle = std::fmod(G<float>(wheel + kWheelAngle) + ahead / radius * passed, 6.2831853f);
            if (std::isfinite(angle)) G<float>(wheel + kWheelAngle) = angle;
        }
    }
}

bool HostIsThere(uint8_t city) {
    const party::Member host = party::Snapshot().members[0];
    return host.city == city && host.presence != party::Presence::Menu && host.presence != party::Presence::Garage &&
           host.presence != party::Presence::Empty;
}

// Whether the rivals go on here. They have been driving all along, in the place of the host's, and know their way
void Follow(uint32_t first, uint8_t city, double now) {
    const double silent = now - g_heard;
    if (silent < kGoodbye) {
        if (!std::exchange(g_own, false)) return;
        LOGR("net_cars: the host has the rivals again");
        for (uint32_t i = 0; i < g_count; i++) {
            const Parts parts = PartsOf(first + i * kRivalSize + kRacer);
            if (!parts.body || g_rivals[i].track.Empty()) continue;
            const Pose pose = ReadPose(parts.body + kMatrix);
            Sample at = g_rivals[i].track.Newest();
            at.pos = pose.pos, at.turn = Turn(pose);
            g_rivals[i].glide.Hold(at);
        }
    } else if (!g_own && now - g_asked > 0.5) {
        g_asked = now;
        g_own = silent > kPatience || !HostIsThere(city);
        if (g_own) LOGR("net_cars: %.1f s without the host's rivals, they are driven here", silent);
    }
}

}  // namespace

// The rivals of a race or of the city, as it loads: thiscall(), of which a network game may have left out the roads
X86_EXTERN_FUNC(__imp__sub_001E43C0);
X86_FUNC(sub_001E43C0) {
    const uint32_t manager = ctx.ecx;
    const bool online = Online();
    const uint32_t race = R32(kRace), record = race ? R32(race + 4) : 0,
                   wanted = record ? R32(record + kRaceRivals) : 0;
    if (online && wanted) {
        G<uint8_t>(R32(kGameConfig) + kHasRivals) = 1;
        LoadRoads(ctx);
    }
    __imp__sub_001E43C0(ctx, base);
    if (!online || !manager) return;
    const uint32_t made = std::min(R32(manager), party_npcs::kMaxBots), first = R32(manager + 8);
    LOGR("net_cars: %u of %u rivals", made, wanted);
    for (uint32_t i = 0; first && i < made; i++) {
        const uint32_t car = R32(first + i * kRivalSize + kRacer + kCar), model = car ? R32(car + kModel) : 0;
        if (model) G<uint8_t>(model + kModelShown) = 1;
    }
}

namespace net_cars {

void Tick(X86Context& ctx, uint32_t stage) {
    if (!Online() || stage != kCityStage) {
        if (g_manager) ForgetRivals();
        g_players = {};
        party_npcs::ForgetRace();
        return;
    }
    const double now = net_motion::Now();
    SyncPlayers(ctx, now);

    const uint32_t manager = R32(kRivalManager), first = manager ? R32(manager + 8) : 0;
    const uint32_t count = first ? std::min(R32(manager), party_npcs::kMaxBots) : 0;
    const party::Standing room = party::Now();
    if (!count || !room.In()) return;
    if (manager != g_manager || count != g_count) {
        ForgetRivals();
        g_manager = manager;
        g_count = count;
        g_heard = now;  // the host may still be loading: they wait for it rather than drive off
    }
    if (room.state == party::State::Hosting) return SendRivals(first, City());
    ListenRivals(City(), now);
    Follow(first, City(), now);
    if (!g_own) PutRivals(ctx, first, now);
}

}  // namespace net_cars
