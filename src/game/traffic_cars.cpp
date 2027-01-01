#include "game/traffic_cars.h"

#include <algorithm>
#include <array>

#include "common/party_npcs.h"
#include "core/log.h"
#include "game/menus.h"
#include "game/net_session.h"

using namespace net_session;
using menus::ThisCall;
using net_motion::Sample;

namespace {

constexpr uint32_t kHolder = 0x50152C;  // pointer to what holds the traffic manager at +0x8

uint32_t g_ran = 0;  // the last manager that had a frame since the stage began
uint32_t g_stage = 0;

}  // namespace

namespace traffic_cars {

uint32_t Manager() {
    const uint32_t holder = R32(kHolder);
    return g_ran && holder && R32(holder + 8) == g_ran ? g_ran : 0;
}

void Ran(uint32_t manager) { g_ran = manager; }

void Tick(uint32_t stage) {
    if (stage != kCityStage || stage != g_stage || !Manager()) g_ran = 0;
    g_stage = stage;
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

namespace {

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

}  // namespace

// A free one must not go again: the game would write it into the list twice, and in the end past the list's memory
void Remove(X86Context& ctx, uint32_t car) {
    if (!R32(car + kModel) || Free(car)) return;
    W32(car + kParked, 0);
    G<uint8_t>(car + kKeptB) = 0;
    W32(car + kKeptA, 0);
    ThisCall(ctx, kDespawn, car, {});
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

int Make(X86Context& ctx, uint32_t manager, uint32_t slot, uint32_t model, uint32_t lane, uint32_t colour) {
    static uint32_t good = 0;
    if (model >= G<uint16_t>(manager + kModelCount)) return -1;
    // some of a city's models have no cars, and the game would read from nowhere
    const uint32_t models = R32(manager + kModels), wanted = models ? R32(models + model * 4) : 0;
    if (!wanted || !R32(wanted + kPool)) return -1;
    std::array<uint32_t, 4> lanes{};
    size_t count = 0;
    for (uint32_t own : {lane, good})
        if (Takes(own)) lanes[count++] = own;
    for (uint32_t other = 0; other < 256 && count < lanes.size(); other++)
        if (Takes(other)) lanes[count++] = other;
    for (uint32_t at : {slot, 0xFFFFFFFFu}) {
        for (size_t i = 0; i < count; i++) {
            const int made = int(ThisCall(ctx, kSpawn, manager, {at, model, lanes[i], 0, colour}));
            if (made < 0 || uint32_t(made) >= Slots(manager)) continue;
            good = lanes[i];
            return made;
        }
    }
    LOG_FIRST(8, "traffic_cars: no room for a car of model %u", model);
    return -1;
}

}  // namespace traffic_cars
