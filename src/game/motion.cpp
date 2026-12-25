// People, wheels and what the wind moves are taken for part of the city: they are small, and the ways of enlarging let go
// of what does not match.
#include "game/motion.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <unordered_map>
#include <utility>

#include "game/city_parts.h"
#include "game/race_cars.h"

using kernel::G;
using kernel::R32;
using scene::Camera;
using scene::Dot;
using scene::Vec3;
using scene::operator+;
using scene::operator-;

namespace {

constexpr float kFarCut = 15, kTurnCut = 0.7f, kZoomCut = 1.3f;  // a camera that goes further in a frame is another one
constexpr float kFarBody = 15;                                   // and a vehicle, one put somewhere else
constexpr size_t kMostBodies = 64;
constexpr float kSpare = 0.1f;  // what roofs, wings and bumpers put on by the player reach out of a race car's box
constexpr Vec3 kAllSpare{kSpare, kSpare, kSpare};
constexpr float kOverGround = 0.08f;  // the road under a vehicle stays the city's

// drawings of traffic: axes and place, the model, and in it how far the vehicle reaches from its middle
constexpr uint32_t kTraffic = 0x44D1B4, kTrafficAxes = 0x24, kTrafficModel = 0x128, kTrafficRadius = 0x270;
constexpr uint32_t kTrain = 0x44D230, kTrainAxes = 0x40;
constexpr float kTrafficHalfWidth = 1.7f, kTrafficHeight = 4.5f;
constexpr float kTrainHalfWidth = 2.2f, kTrainHalfLength = 14, kTrainHeight = 5;

struct Pose {
    std::array<Vec3, 3> axes;
    Vec3 place;
};
std::optional<Camera> g_camera;                 // the last frame's
std::unordered_map<uint32_t, Pose> g_vehicles;  // by drawing

Pose ReadPose(uint32_t va) {
    using city_parts::Read;
    return {{Read(va), Read(va + 12), Read(va + 24)}, Read(va + 36)};
}

std::array<Vec3, 3> Axes(const Camera& c) { return {c.right, c.up, c.back}; }

bool Cut(const Camera& now, const Camera& before) {
    Vec3 way = now.place - before.place;
    float zoom = now.high / before.high;
    return Dot(way, way) > kFarCut * kFarCut || Dot(now.back, before.back) < kTurnCut || zoom > kZoomCut ||
           zoom < 1 / kZoomCut;
}

struct Box {
    Vec3 low, high;
};

motion::Body MakeBody(const Camera& now, const Camera& before, const Pose& pose, const Pose& was, const Box& box) {
    motion::Body body{};
    auto seen = Axes(now), seen_before = Axes(before);
    Vec3 to_camera = now.place - pose.place, moved = was.place - before.place;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            body.own[i][j] = Dot(pose.axes[i], seen[j]);
            body.before[i][j] = Dot(seen_before[i], was.axes[j]);
        }
        body.own[i][3] = Dot(pose.axes[i], to_camera);
        body.before[i][3] = Dot(seen_before[i], moved);
        body.low[i] = box.low[i];
        body.high[i] = box.high[i];
    }
    return body;
}

const char* const kHlsl = VIEW_HLSL(R"(
    float2 jitter; float2 slopes;
    float4 own[3]; float4 before[3];
    float4 low; float4 high_;
)") R"(
float2 move(float4 p : SV_Position) : SV_Target {
    float2 at = p.xy - jitter;
    float3 seen = float3((at - middle) / scale * float2(wide, high), -1) * Ahead(p.xy);
    float4 here = float4(seen, 1);
    float4 mine = float4(dot(own[0], here), dot(own[1], here), dot(own[2], here), 1);
    if (any(mine.xyz < low.xyz) || any(mine.xyz > high_.xyz)) discard;
    float3 was = float3(dot(before[0], mine), dot(before[1], mine), dot(before[2], mine));
    if (was.z > -0.05) return 0;
    return middle + was.xy / -was.z / slopes * scale - at;
}
)";

struct Constants {
    view::View view;
    float jitter[2], slopes[2];
    motion::Body body;
};
static_assert(sizeof(Constants) <= gpu::kPassBytes);

// the pixels a body's box may show in; false when none
bool Bounds(const view::View& v, const motion::Body& body, const gpu::Picture& out, int32_t rect[4]) {
    float least[2] = {float(out.w), float(out.h)}, most[2] = {0, 0};
    int behind = 0;
    for (int corner = 0; corner < 8; corner++) {
        float from[3], seen[3];
        for (int i = 0; i < 3; i++) from[i] = (corner >> i & 1 ? body.high[i] : body.low[i]) - body.own[i][3];
        for (int j = 0; j < 3; j++) {
            seen[j] = body.own[0][j] * from[0] + body.own[1][j] * from[1] + body.own[2][j] * from[2];
        }
        if (seen[2] > -0.1f) {
            behind++;
            continue;
        }
        float at[2] = {v.middle[0] - seen[0] / seen[2] / v.wide * v.scale[0],
                       v.middle[1] - seen[1] / seen[2] / v.high * v.scale[1]};
        for (int i = 0; i < 2; i++) {
            least[i] = std::min(least[i], at[i]);
            most[i] = std::max(most[i], at[i]);
        }
    }
    if (behind == 8) return false;
    float size[2] = {float(out.w), float(out.h)};
    for (int i = 0; i < 2; i++) {
        rect[i] = behind ? 0 : int32_t(std::clamp(least[i] - 1, 0.0f, size[i]));
        rect[i + 2] = int32_t(behind ? size[i] : std::clamp(most[i] + 2, 0.0f, size[i]));
    }
    return rect[0] < rect[2] && rect[1] < rect[3];
}

}  // namespace

namespace motion {

std::vector<float> Of(const Camera& now) {
    const Camera before = std::exchange(g_camera, now).value_or(now);
    std::vector<Body> bodies;
    constexpr float kAll = std::numeric_limits<float>::max();
    const Pose still{{Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}}, now.place};
    bodies.push_back(MakeBody(now, before, still, still, {{-kAll, -kAll, -kAll}, {kAll, kAll, kAll}}));

    std::unordered_map<uint32_t, Pose> vehicles;
    auto add = [&](uint32_t drawing, const Pose& pose, const Box& box) {
        vehicles[drawing] = pose;
        auto last = g_vehicles.find(drawing);
        Vec3 way = last == g_vehicles.end() ? Vec3{} : pose.place - last->second.place;
        bool same = last != g_vehicles.end() && Dot(way, way) < kFarBody * kFarBody;
        if (bodies.size() < kMostBodies) bodies.push_back(MakeBody(now, before, pose, same ? last->second : pose, box));
    };
    // the race's cars first and drawn last: theirs is the box that fits
    std::vector<race_cars::Car> cars = race_cars::List();
    for (const race_cars::Car& car : cars) {
        add(car.drawing, {car.axes, car.place},
            {{car.low[0] - kSpare, kOverGround, car.low[2] - kSpare}, car.high + kAllSpare});
    }
    city_parts::ForEach(city_parts::kTraffic, kTraffic, [&](uint32_t it) {
        uint32_t model = R32(it + kTrafficModel);
        if (!model) return;
        float along = G<float>(model + kTrafficRadius);
        add(it, ReadPose(it + kTrafficAxes),
            {{-kTrafficHalfWidth, kOverGround, -along}, {kTrafficHalfWidth, kTrafficHeight, along}});
    });
    city_parts::ForEach(city_parts::kTrains, kTrain, [&](uint32_t it) {
        add(it, ReadPose(it + kTrainAxes),
            {{-kTrainHalfWidth, kOverGround, -kTrainHalfLength}, {kTrainHalfWidth, kTrainHeight, kTrainHalfLength}});
    });
    std::reverse(bodies.begin() + 1, bodies.end());
    g_vehicles = std::move(vehicles);

    Movement movement{before.wide, before.high, Cut(now, before) ? 1.0f : 0.0f, float(bodies.size())};
    std::vector<float> out((sizeof(movement) + bodies.size() * sizeof(Body)) / sizeof(float));
    std::memcpy(out.data(), &movement, sizeof(movement));
    std::memcpy(out.data() + sizeof(movement) / sizeof(float), bodies.data(), bodies.size() * sizeof(Body));
    return out;
}

bool Draw(gpu::RenderContext& context, gpu::Picture& depth, const view::View& fitted, const float jitter[2],
          const Movement& movement, const Body* bodies, gpu::Picture& out) {
    Constants c{.view = fitted, .jitter = {jitter[0], jitter[1]}, .slopes = {movement.wide, movement.high}};
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "move", .in = {&depth}, .constants = &c, .bytes = sizeof(c)};
    for (size_t i = 0; i < size_t(movement.bodies); i++) {
        c.body = bodies[i];
        if (i && !Bounds(fitted, c.body, out, pass.rect)) continue;
        if (!context.RunPass(pass, out)) return false;
    }
    return true;
}

}  // namespace motion
