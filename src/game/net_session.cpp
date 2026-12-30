#include "game/net_session.h"

#include <algorithm>
#include <cstring>

#include "common/party.h"
#include "core/log.h"
#include "game/city_parts.h"
#include "game/menus.h"

using menus::ThisCall;
using net_motion::Pose;
using net_motion::Vec3;

namespace net_session {

namespace {

constexpr uint32_t kPlayerCar = 0x14, kCarSim = 8, kCarModel = 0xC, kCarBody = 0x1C, kBodyMatrix = 0x10;
constexpr uint32_t kModelShown = 0x12D;  // uint8 of a car's model
constexpr uint32_t kSimCollider = 0x68, kColliderBody = 4, kColliderMotion = 0x10;
constexpr uint32_t kSetMatrix = 0x2A35A0;                         // thiscall(matrix) on a phCollider
constexpr uint32_t kSetVelocity = 0x3432B0, kSetSpin = 0x343300;  // thiscall(vector) on its phInertialCS

constexpr uint32_t kNew = 0x1B3B90;  // cdecl(size)
constexpr uint32_t kRoadsSize = 0x64;
constexpr uint32_t kMakeRoads = 0x2B8B20;  // thiscall(), which sets kRoadGraph
constexpr uint32_t kReadRoads = 0x2BA1B0;  // thiscall(city's name, 1)
constexpr uint32_t kCityName = 0x2693F0;   // cdecl()

uint32_t Config() { return R32(kGameConfig); }

}  // namespace

bool Online() { return Config() && G<uint8_t>(Config() + kIsNetwork); }

// 0 is the arcade's cruise, 1 the career's
bool OpenCity() { return Config() && R32(Config() + kMode) <= 1; }

uint8_t City() { return Config() ? uint8_t(R32(Config() + kCity)) : party::kNoCity; }

uint32_t LocalSlot() { return Online() ? std::min(R32(Config() + kLocalSlot), kSlots - 1) : 0; }

bool Hosting() {
    const uint32_t manager = R32(kNetManager);
    return manager && R32(manager + 0x10) != 0xFFFFFFFF && R32(manager + 0x10) == R32(manager + 0x18);
}

uint32_t Player(uint32_t slot) {
    const uint32_t players = R32(kPlayers);
    const uint32_t player = players && slot < kSlots ? R32(players + 8 + slot * 4) : 0;
    return city_parts::Filled(player) ? player : 0;
}

uint32_t LocalPlayer() {
    const uint32_t player = Player(LocalSlot());
    return player ? player : Player(0);
}

uint32_t RivalCount() {
    const uint32_t manager = R32(kRivalManager);
    return manager && R32(manager + 8) ? std::min(R32(manager), kSlots) : 0;
}

uint32_t Rival(uint32_t index) { return index < RivalCount() ? R32(R32(kRivalManager) + 8) + index * kRivalSize : 0; }

void ShowRival(uint32_t index) {
    const uint32_t rival = Rival(index), car = rival ? R32(rival + kRivalRacer + kPlayerCar) : 0;
    const uint32_t model = city_parts::Filled(car) ? R32(car + kCarModel) : 0;
    if (model) G<uint8_t>(model + kModelShown) = 1;
}

uint32_t CarMatrix(uint32_t player) {
    const uint32_t car = player ? R32(player + kPlayerCar) : 0;
    const uint32_t body = city_parts::Filled(car) ? R32(car + kCarBody) : 0;
    return city_parts::Filled(body) ? body + kBodyMatrix : 0;
}

bool LocalCar(Pose& out) {
    const uint32_t matrix = CarMatrix(LocalPlayer());
    if (!matrix) return false;
    out = ReadPose(matrix);
    return net_motion::Finite(out.pos) && net_motion::Finite(out.right) && net_motion::Finite(out.up) &&
           net_motion::Finite(out.back);
}

// The matrix alone would leave the collider where it was, and the car driving on from there
void PutLocalCar(X86Context& ctx, const Pose& pose) {
    const uint32_t player = LocalPlayer(), matrix = CarMatrix(player);
    if (!matrix) return;
    const uint32_t sim = R32(R32(player + kPlayerCar) + kCarSim);
    const uint32_t collider = city_parts::Filled(sim) ? R32(sim + kSimCollider) : 0;
    if (!city_parts::Filled(collider) || R32(collider + kColliderBody) + kBodyMatrix != matrix) {
        WritePose(matrix, pose);
        return;
    }
    GuestMatrix to(ctx, pose);
    ThisCall(ctx, kSetMatrix, collider, {to.Address()});
    const uint32_t motion = R32(collider + kColliderMotion);
    if (!city_parts::Filled(motion) || !R32(motion)) return;
    WriteVec(to.Address(), {});
    ThisCall(ctx, kSetVelocity, motion, {to.Address()});
    ThisCall(ctx, kSetSpin, motion, {to.Address()});
}

uint32_t LoadRoads(X86Context& ctx) {
    if (const uint32_t roads = R32(kRoadGraph)) return roads;
    const uint32_t made = CallGuest(ctx, kNew, {kRoadsSize});
    if (!made) return 0;
    ThisCall(ctx, kMakeRoads, made, {});
    const uint32_t roads = R32(kRoadGraph);
    if (roads) ThisCall(ctx, kReadRoads, roads, {CallGuest(ctx, kCityName, {}), 1});
    return roads;
}

void LoadNextCity(X86Context& ctx) {
    const uint32_t manager = R32(kStageMgr);
    if (!manager) return;
    const uint32_t request = R32(R32(manager) + 4);
    ThisCall(ctx, request, manager, {kStageUnload});
    ThisCall(ctx, request, manager, {kStageLoadCity});
}

Session Keep() {
    Session s;
    if (!Online()) return s;
    const uint32_t config = Config();
    s.valid = true;
    s.max_players = R32(config + kMaxPlayers);
    s.local_slot = LocalSlot();
    s.network = G<uint16_t>(config + kIsNetwork);
    for (uint32_t i = 0; i < kSlots; i++) {
        s.use_arcade[i] = G<uint8_t>(kUseArcade + i);
        s.selected[i] = G<int16_t>(kSelectedCar + i * 2);
        const uint32_t car = R32(config + kCars + i * kCarStride);
        s.has_car[i] = city_parts::Filled(car);
        if (s.has_car[i]) std::memcpy(s.cars[i].data(), HostPtr(car), kCarSize);
    }
    return s;
}

void Restore(uint32_t config, const Session& s) {
    if (!config || !s.valid) return;
    W32(config + kMaxPlayers, s.max_players);
    W32(config + kLocalSlot, s.local_slot);
    G<uint16_t>(config + kIsNetwork) = s.network;
    for (uint32_t i = 0; i < kSlots; i++) {
        G<uint8_t>(kUseArcade + i) = s.use_arcade[i];
        G<int16_t>(kSelectedCar + i * 2) = s.selected[i];
        const uint32_t car = R32(config + kCars + i * kCarStride);
        if (s.has_car[i] && city_parts::Filled(car)) std::memcpy(HostPtr(car), s.cars[i].data(), kCarSize);
    }
}

GuestMatrix::GuestMatrix(X86Context& ctx, const Pose& pose) : ctx_(ctx), esp_(ctx.esp) {
    ctx.esp -= 48;
    address_ = ctx.esp;
    WritePose(address_, pose);
}

Vec3 ReadVec(uint32_t va) { return {G<float>(va), G<float>(va + 4), G<float>(va + 8)}; }

void WriteVec(uint32_t va, const Vec3& v) {
    for (uint32_t i = 0; i < 3; i++) G<float>(va + i * 4) = v[i];
}

Pose ReadPose(uint32_t va) { return {ReadVec(va), ReadVec(va + 12), ReadVec(va + 24), ReadVec(va + 36)}; }

void WritePose(uint32_t va, const Pose& pose) {
    WriteVec(va, pose.right);
    WriteVec(va + 12, pose.up);
    WriteVec(va + 24, pose.back);
    WriteVec(va + 36, pose.pos);
}

}  // namespace net_session
