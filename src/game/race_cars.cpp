#include "game/race_cars.h"

#include <unordered_map>

#include "game/city_parts.h"

using city_parts::Read;
using kernel::R32;
using scene::Vec3;

namespace {

constexpr uint32_t kCarDrawing = 0x454D1C;  // the vtable of a car's
// a car's drawing: the car it is of at -4, its model, its axes across, up and along, and its place
constexpr uint32_t kOwner = 0xFFFFFFFC, kModel = 0x10, kAxes = 0x98, kPlace = 0xBC;
constexpr uint32_t kBoxLow = 0x8, kBoxHigh = 0x14;  // in what BoxOf returns

struct Pose {
    std::array<Vec3, 3> axes;
    Vec3 place;
};
Pose PoseOf(uint32_t drawing) {
    uint32_t axes = drawing + kAxes;
    return {{Read(axes), Read(axes + 12), Read(axes + 24)}, Read(drawing + kPlace)};
}

// By drawing. What the game draws of a car is a frame behind the place it has for it, half a metre at full speed; ours
// has to meet what is in the picture
std::unordered_map<uint32_t, Pose> g_drawn, g_next;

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

void NextFrame() {
    g_drawn.swap(g_next);
    g_next.clear();
    city_parts::ForEach(city_parts::kRaceCars, kCarDrawing, [](uint32_t it) { g_next[it] = PoseOf(it); });
}

std::vector<Car> List() {
    std::vector<Car> cars;
    city_parts::ForEach(city_parts::kRaceCars, kCarDrawing, [&](uint32_t it) {
        uint32_t box = BoxOf(it);
        if (!box) return;
        auto drawn = g_drawn.find(it);
        Pose pose = drawn == g_drawn.end() ? PoseOf(it) : drawn->second;
        cars.push_back({.drawing = it,
                        .model = R32(it + kModel),
                        .axes = pose.axes,
                        .place = pose.place,
                        .low = Read(box + kBoxLow),
                        .high = Read(box + kBoxHigh)});
    });
    return cars;
}

}  // namespace race_cars
