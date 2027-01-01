// What the wind moves is taken for part of the city: it is small, and the ways of enlarging let go of what does not match. The wheels of the race's cars come apart, for motion_blur.cpp alone.
#include "game/motion.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <unordered_map>
#include <utility>

#include "common/upscaling.h"
#include "game/city_parts.h"
#include "game/frame_between.h"
#include "game/mod_objects.h"
#include "game/motion_blur.h"
#include "game/race_cars.h"

using kernel::G;
using kernel::R32;
using scene::Camera;
using scene::Dot;
using scene::Vec3;
using scene::operator+;
using scene::operator-;
using scene::operator*;

namespace {

constexpr float kFarCut = 15, kTurnCut = 0.7f, kZoomCut = 1.3f;  // a camera that goes further in a frame is another one
constexpr float kFastest = 200, kZoomJump = 0.05f;               // metres a second that a film follows, and its lens
constexpr float kFarBody = 15;                                   // and a vehicle, one put somewhere else
constexpr size_t kMostBodies = 96;
constexpr float kSpare = 0.1f;  // what roofs, wings and bumpers put on by the player reach out of a race car's box
constexpr Vec3 kAllSpare{kSpare, kSpare, kSpare};
constexpr float kTyresSeen = 40;        // metres
constexpr float kMirroredSeen = 60;     // metres
constexpr float kMirroredSpare = 0.1f;  // where a ray hits is known to about this
constexpr float kOverGround = 0.08f;    // the road under a vehicle stays the city's

// drawings of traffic: axes and place, the model, and in it how far the vehicle reaches from its middle
constexpr uint32_t kTraffic = 0x44D1B4, kTrafficAxes = 0x24, kTrafficModel = 0x128, kTrafficRadius = 0x270;
constexpr uint32_t kTrain = 0x44D230, kTrainAxes = 0x40;
constexpr float kTrafficHalfWidth = 1.7f, kTrafficHeight = 4.5f;
constexpr float kTrainHalfWidth = 2.2f, kTrainHalfLength = 14, kTrainHeight = 5;

constexpr float kAll = std::numeric_limits<float>::max();  // of the city, whose box holds everything

struct Pose {
    std::array<Vec3, 3> axes;
    Vec3 place;
};
// what a view last showed: two players have one each
struct Shown {
    Camera camera;
    std::unordered_map<uint32_t, Pose> vehicles;  // by drawing
    uint32_t when = 0;
};
std::unordered_map<int, Shown> g_views;  // by where they are in the picture
uint32_t g_shown = 0;                    // views so far
constexpr uint32_t kPlayers = 4;
constexpr uint32_t kFrameSeconds = 0x4B2D58;  // that this frame lasts, as src/game/frame_rate.cpp has it
constexpr float kMostTurn = 1.5f;             // radians of a wheel in a picture: from there on it is a smear anyway

Pose ReadPose(uint32_t va) {
    using city_parts::Read;
    return {{Read(va), Read(va + 12), Read(va + 24)}, Read(va + 36)};
}

std::array<Vec3, 3> Axes(const Camera& c) { return {c.right, c.up, c.back}; }

// The game's cameras also jump a little, the race's introduction to the lens of play and to its next shot: where all was
// is known, but nothing moved there on the way, and a film would not show it
bool Jumps(const Camera& now, const Camera& before, float step) {
    Vec3 way = now.place - before.place;
    float far = std::max(kFastest * step, 1.0f);
    return Dot(way, way) > far * far || std::abs(now.high / before.high - 1) > kZoomJump;
}

struct Box {
    Vec3 low, high;
};

// where a vehicle was a frame ago, or where it is when that is not known
Pose Was(const std::unordered_map<uint32_t, Pose>& before, uint32_t drawing, const Pose& pose) {
    auto last = before.find(drawing);
    if (last == before.end()) return pose;
    Vec3 way = pose.place - last->second.place;
    return Dot(way, way) < kFarBody * kFarBody ? last->second : pose;
}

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

motion::Wheel Rolling(const Camera& now, const race_cars::Wheel& wheel) {
    const float turn = std::clamp(wheel.spin * motion_blur::Seconds(), -kMostTurn, kMostTurn);
    motion::Wheel out{.half = wheel.width * 0.5f, .radius = wheel.radius, .turn = turn};
    const auto seen = Axes(now);
    for (size_t i = 0; i < 3; i++) {
        for (size_t j = 0; j < 3; j++) out.own[i][j] = Dot(wheel.axes[i], seen[j]);
        out.own[i][3] = Dot(wheel.axes[i], now.place - wheel.place);
    }
    return out;
}

const char* const kHlsl = VIEW_HLSL(R"(
    float2 jitter; float2 slopes;
    float4 own[3]; float4 before[3];
    float4 low; float4 high_;
    float4 city_own[3]; float4 city_before[3];
)") R"(
Texture2D<float2> mirrored : register(t1);  // metres to what the road reflects, and how bright it is
Texture2D<float2> ways : register(t1);      // what Draw made

// Three rows by themselves and never one call within another: given arrays, Microsoft's compiler makes the inner call of
// By(b, By(a, v)) wrong by metres
#define BY(rows, v) By(rows[0], rows[1], rows[2], v)
float3 By(float4 x, float4 y, float4 z, float4 v) { return float3(dot(x, v), dot(y, v), dot(z, v)); }

float2 move(float4 p : SV_Position) : SV_Target {
    float2 at = p.xy - jitter;
    float3 seen = float3((at - middle) / scale * float2(wide, high), -1) * Ahead(p.xy);
    float4 here = float4(seen, 1);
    float4 mine = float4(dot(own[0], here), dot(own[1], here), dot(own[2], here), 1);
    if (any(mine.xyz < low.xyz) || any(mine.xyz > high_.xyz)) discard;
    // the corners of a tyre's box hold the road around it
    if (high_.w > 0 && length(mine.yz - float2(high_.y, (low.z + high_.z) / 2)) > high_.w) discard;
    float3 was = float3(dot(before[0], mine), dot(before[1], mine), dot(before[2], mine));
    if (was.z > -0.05) return 0;
    return middle + was.xy / -was.z / slopes * scale - at;
}

// FSR 3 tells two surfaces apart from about 4 % of their distance on
static const float NEARER = 0.92, OWN = 0.5;  // pixels off the city's movement: this moves by itself
float apart(float4 p : SV_Position) : SV_Target {
    float d = depth.Load(int3(p.xy, 0)).r;
    float2 at = p.xy - jitter;
    float4 here = float4(float3((at - middle) / scale * float2(wide, high), -1) * Ahead(p.xy), 1);
    float4 mine = float4(dot(own[0], here), dot(own[1], here), dot(own[2], here), 1);
    float3 was = float3(dot(before[0], mine), dot(before[1], mine), dot(before[2], mine));
    if (was.z > -0.05) return d;
    float2 city = middle + was.xy / -was.z / slopes * scale - at;
    if (length(ways.Load(int3(p.xy, 0)) - city) < OWN) return d;
    return saturate((d + depth_scale - 1) / NEARER - (depth_scale - 1));
}

// What the road reflects moves as something under it would, not as the road does
static const float BRIGHT = 0.1;  // from there on the reflection is what one sees, not the asphalt
float2 mirror(float4 p : SV_Position) : SV_Target {
    float2 far = mirrored.Load(int3(p.xy, 0));
    if (far.y < BRIGHT) discard;
    float2 at = p.xy - jitter;
    float3 road = float3((at - middle) / scale * float2(wide, high), -1) * Ahead(p.xy);
    float3 normal = Normal(p.xy, Place(p.xy));
    float4 mine = float4(BY(own, float4(road + reflect(normalize(road), normal) * far.x, 1)), 1);
    if (any(mine.xyz < low.xyz) || any(mine.xyz > high_.xyz)) discard;
    float3 was = BY(before, mine);
    float4 road_there = float4(BY(city_own, float4(road, 1)), 1), way = float4(BY(city_own, float4(normal, 0)), 0);
    float3 road_was = BY(city_before, road_there);
    normal = BY(city_before, way);
    was -= 2 * dot(was - road_was, normal) * normal;
    if (was.z > -0.05) return 0;
    return middle + was.xy / -was.z / slopes * scale - at;
}
)";

struct Constants {
    view::View view;
    float jitter[2], slopes[2];
    motion::Body body;
    float city[2][3][4];
};
static_assert(sizeof(Constants) <= gpu::kPassBytes);

}  // namespace

namespace motion {

bool Wanted() { return upscaling::Usable() > upscaling::kFsr1 || motion_blur::Wanted() || frame_between::Wanted(); }

bool Cut(const Camera& now, const Camera& before) {
    Vec3 way = now.place - before.place;
    float zoom = now.high / before.high;
    return Dot(way, way) > kFarCut * kFarCut || Dot(now.back, before.back) < kTurnCut || zoom > kZoomCut ||
           zoom < 1 / kZoomCut;
}

std::vector<float> Of(const Camera& now) {
    const int where = int(now.middle[0]) * 4096 + int(now.middle[1]);
    auto kept = g_views.find(where);
    const bool known = kept != g_views.end() && g_shown - kept->second.when < kPlayers;
    Shown last = known ? std::move(kept->second) : Shown{.camera = now};
    const Camera& before = last.camera;
    std::vector<Body> bodies;
    const Pose still{{Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}}, now.place};
    bodies.push_back(MakeBody(now, before, still, still, {{-kAll, -kAll, -kAll}, {kAll, kAll, kAll}}));

    std::unordered_map<uint32_t, Pose> vehicles;
    auto add = [&](uint32_t drawing, const Pose& pose, const Box& box) {
        vehicles[drawing] = pose;
        const Pose was = Was(last.vehicles, drawing, pose);
        if (bodies.size() < kMostBodies) bodies.push_back(MakeBody(now, before, pose, was, box));
    };
    // the race's cars first and drawn last: theirs is the box that fits
    std::vector<race_cars::Car> cars = race_cars::List();
    std::vector<bool> is_bike;
    is_bike.reserve(cars.size());
    for (const race_cars::Car& car : cars) {
        const auto car_wheels = race_cars::Wheels(car);
        const bool bike = car_wheels.size() <= 2 || (car.high[0] - car.low[0]) < 1.2f;
        is_bike.push_back(bike);
        // Motorcycles have a rider whose torso, arms, and head sit above the bike's chassis box:
        // extend the box so the rider keeps the bike's motion vector instead of smearing against the city.
        const Box box = bike ? Box{{car.low[0] - 0.30f, kOverGround, car.low[2] - 0.20f},
                                   {car.high[0] + 0.30f, car.high[1] + 0.85f, car.high[2] + 0.20f}}
                             : Box{{car.low[0] - kSpare, kOverGround, car.low[2] - kSpare}, car.high + kAllSpare};
        add(car.drawing, {car.axes, car.place}, box);
        // the tyres go down to the road, below the car's box
        const Vec3 to = car.place - now.place;
        if (Dot(to, to) > kTyresSeen * kTyresSeen) continue;
        const Pose pose{car.axes, car.place}, was = Was(last.vehicles, car.drawing, pose);
        for (const race_cars::Wheel& wheel : car_wheels) {
            if (bodies.size() == kMostBodies) break;
            const Vec3 from = wheel.place - car.place;
            const Vec3 at{Dot(from, car.axes[0]), Dot(from, car.axes[1]), Dot(from, car.axes[2])};
            const float half = wheel.width * 0.5f + 0.05f, r = wheel.radius;
            bodies.push_back(MakeBody(now, before, pose, was, {at - Vec3{half, r - 0.015f, r}, at + Vec3{half, 0, r}}));
            bodies.back().high[3] = r;
        }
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
    for (const mod_objects::Moving& it : mod_objects::Moved())
        add(0xF0000000 | it.id, {it.axes, it.place}, {it.low, it.high});  // no address of the console's
    std::reverse(bodies.begin() + 1, bodies.end());

    const float step = G<float>(kFrameSeconds);
    Movement movement{.wide = before.wide,
                      .high = before.high,
                      .cut = !known || Cut(now, before) ? 1.0f : 0.0f,
                      .bodies = float(bodies.size())};
    std::vector<Wheel> wheels;
    if (motion_blur::Wanted() && step > 0 && !movement.cut && !Jumps(now, before, step)) {
        movement.frames = motion_blur::Seconds() / step;
        for (size_t i = 0; i < cars.size(); ++i) {
            // Skip rotational wheel-cylinder blur on motorcycles: their rear fender, plate, and swingarm
            // wrap tightly around the wheel cylinder and get smeared across the tyre from behind.
            if (is_bike[i]) continue;
            for (const race_cars::Wheel& wheel : race_cars::Wheels(cars[i])) wheels.push_back(Rolling(now, wheel));
        }
        movement.wheels = float(wheels.size());
    }
    std::vector<people_motion::Limbs> people = people_motion::Of(now, before, where);
    if (movement.cut) people.clear();
    movement.people = float(people.size());
    g_views[where] = {.camera = now, .vehicles = std::move(vehicles), .when = g_shown++};
    std::vector<float> out(Floats(movement));
    std::memcpy(out.data(), &movement, sizeof(movement));
    std::memcpy(out.data() + kMovementFloats, bodies.data(), bodies.size() * sizeof(Body));
    float* rest = out.data() + kMovementFloats + bodies.size() * kBodyFloats;
    if (!wheels.empty()) std::memcpy(rest, wheels.data(), wheels.size() * sizeof(Wheel));
    rest += wheels.size() * (sizeof(Wheel) / 4);
    if (!people.empty()) std::memcpy(rest, people.data(), people.size() * sizeof(people[0]));
    return out;
}

bool Draw(gpu::RenderContext& context, gpu::Picture& depth, const view::View& fitted, const float jitter[2],
          const Movement& movement, const Body* bodies, gpu::Picture& out) {
    Constants c{.view = fitted, .jitter = {jitter[0], jitter[1]}, .slopes = {movement.wide, movement.high}};
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "move", .in = {&depth}, .constants = &c, .bytes = sizeof(c)};
    for (size_t i = 0; i < size_t(movement.bodies); i++) {
        c.body = bodies[i];
        if (i && !Bounds(fitted, c.body.own, c.body.low, c.body.high, out, pass.rect)) continue;
        if (!context.RunPass(pass, out)) return false;
    }
    const auto* people = reinterpret_cast<const people_motion::Limbs*>(
        reinterpret_cast<const Wheel*>(bodies + size_t(movement.bodies)) + size_t(movement.wheels));
    return people_motion::Draw(context, depth, fitted, jitter, c.slopes, bodies[0].own, people, size_t(movement.people),
                               out);
}

bool Mirror(gpu::RenderContext& context, gpu::Picture& depth, const view::View& fitted, const float jitter[2],
            const Movement& movement, const Body* bodies, gpu::Picture& mirrored, gpu::Picture& out) {
    if (mirrored.w != out.w || mirrored.h != out.h) return true;
    Constants c{.view = fitted, .jitter = {jitter[0], jitter[1]}, .slopes = {movement.wide, movement.high}};
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "mirror", .in = {&depth, &mirrored}, .constants = &c, .bytes = sizeof(c)};
    std::memcpy(c.city[0], bodies[0].own, sizeof(c.city[0]));
    std::memcpy(c.city[1], bodies[0].before, sizeof(c.city[1]));
    for (size_t i = 0; i < size_t(movement.bodies); i++) {
        c.body = bodies[i];
        std::fill_n(pass.rect, 4, 0);
        if (i) {
            const Vec3 to{c.body.own[0][3], c.body.own[1][3], c.body.own[2][3]};
            if (Dot(to, to) > kMirroredSeen * kMirroredSeen) continue;
            for (int j = 0; j < 3; j++) c.body.low[j] -= kMirroredSpare, c.body.high[j] += kMirroredSpare;
            const float under[3] = {c.body.low[0], -c.body.high[1], c.body.low[2]};
            if (!Bounds(fitted, c.body.own, under, c.body.high, out, pass.rect)) continue;
        }
        if (!context.RunPass(pass, out)) return false;
    }
    return true;
}

bool Apart(gpu::RenderContext& context, gpu::Picture& depth, const view::View& fitted, const float jitter[2],
           const Movement& movement, const Body& city, gpu::Picture& ways, gpu::Picture& out) {
    const Constants c{
        .view = fitted, .jitter = {jitter[0], jitter[1]}, .slopes = {movement.wide, movement.high}, .body = city};
    return context.RunPass({.hlsl = kHlsl, .ps = "apart", .in = {&depth, &ways}, .constants = &c, .bytes = sizeof(c)},
                           out);
}

bool Bounds(const view::View& v, const float own[3][4], const float low[3], const float high[3],
            const gpu::Picture& out, int32_t rect[4]) {
    float least[2] = {float(out.w), float(out.h)}, most[2] = {0, 0};
    int behind = 0;
    for (int corner = 0; corner < 8; corner++) {
        float from[3], seen[3];
        for (int i = 0; i < 3; i++) from[i] = (corner >> i & 1 ? high[i] : low[i]) - own[i][3];
        for (int j = 0; j < 3; j++) {
            seen[j] = own[0][j] * from[0] + own[1][j] * from[1] + own[2][j] * from[2];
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

}  // namespace motion
