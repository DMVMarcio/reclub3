#include "game/race_cars.h"

#include "xdk/hle.h"

using namespace kernel;
using scene::Vec3;

namespace {

// the race's cars, one of the parts of the city: a list of groups, each with a list of things to draw
constexpr uint32_t kParts = 0x507104, kCarPart = 10;
constexpr uint32_t kPartOn = 0x10, kFirstGroup = 0xC, kNextGroup = 0x18;
constexpr uint32_t kFirstDrawing = 0x1C, kNextDrawing = 0x8;
constexpr uint32_t kCarDrawing = 0x454D1C;  // the vtable of a car's
// a car's drawing: the car it is of at -4, its model, its axes across, up and along, and its place
constexpr uint32_t kOwner = 0xFFFFFFFC, kModel = 0x10, kAxes = 0x98, kPlace = 0xBC;
constexpr uint32_t kBoxLow = 0x8, kBoxHigh = 0x14;  // in what BoxOf returns

Vec3 Read(uint32_t va) { return {G<float>(va), G<float>(va + 4), G<float>(va + 8)}; }

// the car's box in its own axes, as its neon takes it (0xFABAE), or 0
uint32_t BoxOf(uint32_t drawing) {
    uint32_t va = R32(drawing + kOwner);
    for (uint32_t offset : {0x8, 0x4, 0x1C, 0x4, 0xC}) {
        if (!va) return 0;
        va = R32(va + offset);
    }
    return va;
}

}  // namespace

namespace race_cars {

std::vector<Car> List() {
    std::vector<Car> cars;
    uint32_t part = R32(R32(kParts) + kCarPart * 4);
    if (!part || !G<uint8_t>(part + kPartOn)) return cars;
    for (uint32_t group = R32(part + kFirstGroup); group; group = R32(group + kNextGroup)) {
        for (uint32_t it = R32(group + kFirstDrawing); it; it = R32(it + kNextDrawing)) {
            uint32_t box = R32(it) == kCarDrawing ? BoxOf(it) : 0;
            if (!box) continue;
            cars.push_back({.model = R32(it + kModel),
                            .axes = {Read(it + kAxes), Read(it + kAxes + 12), Read(it + kAxes + 24)},
                            .place = Read(it + kPlace),
                            .low = Read(box + kBoxLow),
                            .high = Read(box + kBoxHigh)});
        }
    }
    return cars;
}

}  // namespace race_cars
