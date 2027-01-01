#include "game/race_cars.h"

#include <algorithm>
#include <bit>

#include "game/city_parts.h"
#include "game/menus.h"

using city_parts::Read;
using kernel::R32;
using namespace scene;

namespace {

constexpr uint32_t kCarDrawing = 0x454D1C;  // the vtable of a car's
// a car's drawing: the car it is of at -4, its model, its axes across, up and along, and its place
constexpr uint32_t kOwner = 0xFFFFFFFC, kModel = 0x10, kAxes = 0x98, kPlace = 0xBC;
constexpr uint32_t kBoxLow = 0x8, kBoxHigh = 0x14;  // in what BoxOf returns

// the body of a car, its four wheels, and of each of these its axes, its place and what it is like
constexpr uint32_t kBody = 0x8, kWheels = 0xD8, kWheelAxes = 0x10, kWheelPlace = 0x34, kWheelRadius = 0x100,
                   kWheelWidth = 0x104, kWheelSpin = 0x17C;

// The ends of its exhausts, as the flames of nitro find them (0x113F20). What is drawn begins before what the list of
// parts knows: its model, what was built onto it and the places of its bones, a matrix of four rows each
constexpr uint32_t kWhole = 0xFFFFFFF8, kWholeModel = 0x18, kBones = 0xD0, kBoneList = 0xC, kBuilt = 0x2F0;
constexpr uint32_t kBoneSize = 0x30, kBonePlace = 0x24;
constexpr uint32_t kPipesInKits = 0x170C, kPipesInBumpers = 0x3190;  // counts: with neither, it has its own two
constexpr uint32_t kOwnPipes = 0x158C, kKitPipes = 0x296C, kBumperPipes = 0x2E90;
constexpr uint32_t kHasKit = 0x11E8, kKit = 0x11E4, kBumper = 0x1188;
constexpr uint32_t kMostPipes = 4, kMostKits = 64;

struct Pose {
    std::array<Vec3, 3> axes;
    Vec3 place;
};
Pose PoseOf(uint32_t drawing) {
    uint32_t axes = drawing + kAxes;
    return {{Read(axes), Read(axes + 12), Read(axes + 24)}, Read(drawing + kPlace)};
}

// the car's box in its own axes, as its neon takes it (0xFABAE), or 0
uint32_t BoxOf(uint32_t drawing) {
    if (!city_parts::ValidStruct(drawing)) return 0;
    uint32_t va = R32(drawing + kOwner);
    uint32_t step = 0;
    for (uint32_t offset : {0x8, 0x4, 0x1C, 0x4, 0xC}) {
        if (!city_parts::ValidStruct(va)) {
            city_parts::LogInvalidPointer("race_cars::BoxOf", va, step);
            return 0;
        }
        va = R32(va + offset);
        ++step;
    }
    if (!city_parts::ValidStruct(va)) {
        city_parts::LogInvalidPointer("race_cars::BoxOf.result", va, step);
        return 0;
    }
    return va;
}

}  // namespace

namespace race_cars {

const Car* Followed(const std::vector<Car>& cars, const Vec3& viewer) {
    constexpr float kFarthest = 12;  // metres
    const Car* followed = nullptr;
    float nearest = kFarthest * kFarthest;
    for (const Car& car : cars) {
        const Vec3 to = car.place - viewer;
        if (Dot(to, to) < nearest) nearest = Dot(to, to), followed = &car;
    }
    return followed;
}

// see the damage of cars in game-internals.md
void Hurt(X86Context& ctx, uint32_t car, float dent, float scratch) {
    constexpr uint32_t kLooks = 0xC, kCustom = 0x2F0, kZones = 0x1828, kHurtZone = 0xEF6E0, kMostZones = 64;
    const uint32_t looks = city_parts::ValidStruct(car) ? R32(car + kLooks) : 0;
    const uint32_t custom = city_parts::ValidStruct(looks) ? R32(looks + kCustom) : 0;
    if (!city_parts::ValidStruct(custom)) return;
    for (uint32_t zone = 0; zone < std::min(R32(custom + kZones), kMostZones); zone++)
        menus::ThisCall(ctx, kHurtZone, custom,
                        {zone, std::bit_cast<uint32_t>(dent), std::bit_cast<uint32_t>(scratch), 0});
}

std::vector<Car> List() {
    std::vector<Car> cars;
    city_parts::ForEach(city_parts::kRaceCars, kCarDrawing, [&](uint32_t it) {
        uint32_t box = BoxOf(it);
        if (!box) return;
        const Pose pose = PoseOf(it);
        cars.push_back({.drawing = it,
                        .model = R32(it + kModel),
                        .axes = pose.axes,
                        .place = pose.place,
                        .low = Read(box + kBoxLow),
                        .high = Read(box + kBoxHigh)});
    });
    return cars;
}

std::vector<Wheel> Wheels(const Car& car) {
    std::vector<Wheel> wheels;
    if (!city_parts::ValidStruct(car.drawing)) return wheels;
    uint32_t owner = R32(car.drawing + kOwner);
    if (!city_parts::ValidStruct(owner)) {
        city_parts::LogInvalidPointer("race_cars::Wheels.owner", owner);
        return wheels;
    }
    uint32_t body = R32(owner + kBody);
    if (!city_parts::ValidStruct(body)) {
        city_parts::LogInvalidPointer("race_cars::Wheels.body", body);
        return wheels;
    }
    const Pose now = PoseOf(car.drawing);
    for (uint32_t i = 0; i < 4; i++) {
        uint32_t it = R32(body + kWheels + i * 4);
        if (!city_parts::ValidStruct(it)) {
            city_parts::LogInvalidPointer("race_cars::Wheels.wheel", it, i);
            continue;
        }
        Wheel wheel{.radius = kernel::G<float>(it + kWheelRadius),
                    .width = kernel::G<float>(it + kWheelWidth),
                    .spin = kernel::G<float>(it + kWheelSpin)};
        wheel.place = Read(it + kWheelPlace);
        const Vec3 to = wheel.place - now.place;
        if (!(wheel.radius > 0.1f && wheel.radius < 1.5f) || Dot(to, to) > 25) continue;
        for (uint32_t row = 0; row < 3; row++) wheel.axes[row] = Read(it + kWheelAxes + row * 12);
        wheels.push_back(wheel);
    }
    return wheels;
}

std::vector<Vec3> Pipes(const Car& car) {
    std::vector<Vec3> pipes;
    if (!city_parts::ValidStruct(car.drawing)) return pipes;
    const uint32_t whole = car.drawing + kWhole;
    const uint32_t model = R32(whole + kWholeModel), built = R32(whole + kBuilt), skeleton = R32(whole + kBones);
    if (!city_parts::ValidStruct(model) || !city_parts::ValidStruct(skeleton)) return pipes;
    const uint32_t bones = R32(skeleton + kBoneList);
    if (!city_parts::ValidStruct(bones)) return pipes;
    uint32_t list = model + kOwnPipes, count = 2;
    if (R32(model + kPipesInKits) + R32(model + kPipesInBumpers)) {
        if (!city_parts::ValidStruct(built)) return pipes;
        const bool kit = kernel::G<uint8_t>(built + kHasKit);
        const uint32_t which = R32(built + (kit ? kKit : kBumper));
        if (which >= kMostKits) return pipes;
        list = model + (kit ? kKitPipes + which * 16 : kBumperPipes + which * 8);
        if (kit) count = std::min(R32(model + kPipesInKits + which * 4), kMostPipes);
    }
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t bone = R32(list + i * 4);
        if (bone >= 512) continue;  // or none
        const Vec3 place = Read(bones + bone * kBoneSize + kBonePlace), to = place - car.place;
        if (Dot(to, to) < 25) pipes.push_back(place);
    }
    return pipes;
}

}  // namespace race_cars
