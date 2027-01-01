#pragma once
#include <cstdint>

#include "common/net_motion.h"
#include "xdk/hle.h"

// The cars of the city's traffic as the game keeps them, and what can be done with one: for the traffic that players
// share (net_npcs.cpp) and for mods (mod_world.cpp).
namespace traffic_cars {

using namespace kernel;

// the traffic manager's
constexpr uint32_t kModels = 0x30, kModelCount = 0x34;
constexpr uint32_t kSlotCount = 0x12C, kSlots0 = 0x130, kSlotSize = 0x21C;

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

// The city's manager, 0 while there is none that can be read: the menu has one too, and it is gone, with its cars, by the
// first turn of the city, whose own has nothing yet before its first frame
uint32_t Manager();
void Ran(uint32_t manager);  // a frame of a manager begins
void Tick(uint32_t stage);   // each turn of the game's loop, before anyone asks

uint32_t CarAt(uint32_t manager, uint32_t slot);
uint32_t Slots(uint32_t manager);
bool There(uint32_t car);
int ModelOf(uint32_t manager, uint32_t car);  // its number, -1 for none
uint16_t LaneOf(uint32_t car);
// A new one on that lane or, when the game takes none there, on another: its slot, -1 for no room. `slot` is the one
// wanted, the game's choice if that fails
int Make(X86Context& ctx, uint32_t manager, uint32_t slot, uint32_t model, uint32_t lane, uint32_t colour);
void Remove(X86Context& ctx, uint32_t car);
net_motion::Sample Standing(uint32_t car);
void TellLevel(X86Context& ctx, uint32_t car);                               // that it was moved
void PutBody(X86Context& ctx, uint32_t body, const net_motion::Sample& at);  // one that is thrown about, with its speed

}  // namespace traffic_cars
