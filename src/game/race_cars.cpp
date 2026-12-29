#include "game/race_cars.h"

#include "game/city_parts.h"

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

}  // namespace race_cars
