// A soft shadow under the player's car and the rivals', in place of the game's: a flat outline that moves with the car
// (0x106E30), so tight and faint that the car seems to float, and that a kerb or a ramp cuts.
//
// It goes over the picture once the ground is in it and no car is: each pixel's depth tells the place it shows, and that
// place is as dark as the car above it is near. So the shadow follows kerbs and ramps, and in a jump it stays on the
// ground, wider and fainter.
#include "game/car_shadow.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <vector>

#include "common/effects.h"
#include "xdk/d3d8.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

// of the city's phases (0x92960): the first one after the ground's, and the one after the game's own shadows
constexpr uint32_t kCarPhase = 0x10, kLastPhase = 0x800;
constexpr uint32_t kMakeSpace = 0x416850;  // D3DDevice_MakeSpace, stdcall()

// the race's cars, one of the parts of the city: a list of groups, each with a list of things to draw
constexpr uint32_t kParts = 0x507104, kCarPart = 10;
constexpr uint32_t kPartOn = 0x10, kFirstGroup = 0xC, kNextGroup = 0x18;
constexpr uint32_t kFirstDrawing = 0x1C, kNextDrawing = 0x8;
constexpr uint32_t kCarDrawing = 0x454D1C;  // the vtable of a car's
// a car's drawing: the car it is of at -4, its model, its axes across, up and along, and its place
constexpr uint32_t kOwner = 0xFFFFFFFC, kModel = 0x10, kAxes = 0x98, kPlace = 0xBC;
constexpr uint32_t kBoxLow = 0x8, kBoxHigh = 0x14;  // in what BoxOf returns

// the camera: its projection, the viewport's matrix and its place in the world, matrices of rows
constexpr uint32_t kCamera = 0x558BB4;
constexpr uint32_t kProjection = 0x4, kViewport = 0x44, kCameraWorld = 0x84;

constexpr float kFar = 90, kFadeFrom = 60;  // metres from the camera
constexpr float kReach = 5;                 // below the car
constexpr float kDarkest = 0.72f;

using Vec3 = std::array<float, 3>;

Vec3 operator+(const Vec3& a, const Vec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vec3 operator-(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec3 operator*(const Vec3& a, float f) { return {a[0] * f, a[1] * f, a[2] * f}; }
float Dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 Read(uint32_t va) { return {G<float>(va), G<float>(va + 4), G<float>(va + 8)}; }

// what the shader takes for a car, and the part of the picture its shadow can be in
struct Shadow {
    // the place a pixel shows, from the middle of the car's lower side: origin + depth * (x * across + y * down + ahead)
    // for a pixel of the console's picture
    float across[3], depth_scale;
    float down[3], depth_offset;
    float ahead[3], darkness;
    float origin[3], reach;
    float up[3], unused;      // the world's
    float half[2], pixel[2];  // half of the car's width and length; a texel in the console's pixels
    float rect[4];
};
static_assert(sizeof(Shadow) % sizeof(float) == 0);
constexpr uint32_t kFloats = sizeof(Shadow) / sizeof(float);
constexpr size_t kConstants = offsetof(Shadow, rect);

const char* const kHlsl = R"(
cbuffer B : register(b1) {
    float3 across; float depth_scale;
    float3 down; float depth_offset;
    float3 ahead; float darkness;
    float3 origin; float reach;
    float3 up; float unused;
    float2 half_size; float2 pixel;
};
Texture2D<float4> depth : register(t0);  // reversed: 1 close by
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}
float4 psmain(float4 p : SV_Position) : SV_Target {
    float away = depth_offset / (depth_scale - 1 + depth.Load(int3(p.xy, 0)).r);
    float2 at = p.xy * pixel;
    float3 place = origin + away * (at.x * across + at.y * down + ahead);
    float height = place.y / up.y;                   // over the lower side of the car, straight up
    float2 under = (place - height * up).xz;         // where on that side the place is
    float drop = max(-height, 0);
    float soft = 0.22 + drop * 0.45;
    float corner = min(0.35, min(half_size.x, half_size.y));
    float2 q = abs(under) - half_size + corner;
    float edge = length(max(q, 0)) + min(max(q.x, q.y), 0) - corner - 0.08;
    float shade = 1 - smoothstep(-soft, soft, edge);
    shade *= 1 - smoothstep(0.12, 0.5, height);      // not on what stands beside the car
    shade *= saturate(1 - drop / reach) / (1 + drop * drop * 0.6);
    return 1 - darkness * shade;
}
)";

// the car's box in its own axes, as its neon takes it (0xFABAE), or 0
uint32_t BoxOf(uint32_t drawing) {
    uint32_t va = R32(drawing + kOwner);
    for (uint32_t offset : {0x8, 0x4, 0x1C, 0x4, 0xC}) {
        if (!va) return 0;
        va = R32(va + offset);
    }
    return va;
}

std::vector<uint32_t> g_models;  // of the cars that have the new shadow in this frame

struct Camera {
    Vec3 right, up, back, place;
    float wide, high;           // the slopes of the view's edges
    float middle[2], scale[2];  // of the picture, in pixels
    float depth_scale, depth_offset;
};

Camera ReadCamera() {
    uint32_t va = R32(kCamera);
    uint32_t world = va + kCameraWorld, projection = va + kProjection, viewport = va + kViewport;
    return {.right = Read(world),
            .up = Read(world + 0x10),
            .back = Read(world + 0x20),
            .place = Read(world + 0x30),
            .wide = 1 / G<float>(projection),
            .high = 1 / G<float>(projection + 0x14),
            .middle = {G<float>(viewport + 0x30), G<float>(viewport + 0x34)},
            .scale = {G<float>(viewport), G<float>(viewport + 0x14)},
            .depth_scale = -G<float>(projection + 0x28),
            .depth_offset = -G<float>(projection + 0x38)};
}

// a car's box standing on the side that is down, be it on its wheels, a side or the roof
struct Standing {
    Vec3 x, y, z;  // y the axis that is upright
    Vec3 foot;     // the middle of the lower side, in the world
    float half[2];
};

Standing Stand(uint32_t drawing, uint32_t box) {
    Vec3 axes[3], low = Read(box + kBoxLow), high = Read(box + kBoxHigh);
    for (uint32_t i = 0; i < 3; i++) axes[i] = Read(drawing + kAxes + i * 12);
    low[1] = 0;  // the box begins above the wheels
    int y = 1;
    for (int i : {0, 2})
        if (std::abs(axes[i][1]) > std::abs(axes[y][1]) + 0.1f) y = i;
    int x = y == 0 ? 1 : 0, z = 3 - x - y;
    Vec3 middle = (low + high) * 0.5f;
    bool turned = axes[y][1] < 0;
    middle[y] = turned ? high[y] : low[y];
    Vec3 foot = Read(drawing + kPlace);
    for (int i = 0; i < 3; i++) foot = foot + axes[i] * middle[i];
    return {.x = axes[x],
            .y = turned ? axes[y] * -1 : axes[y],
            .z = axes[z],
            .foot = foot,
            .half = {(high[x] - low[x]) / 2, (high[z] - low[z]) / 2}};
}

// the part of the picture that the shadow can reach; false when it is out of it
bool Bounds(const Camera& c, const Standing& s, float (&rect)[4]) {
    float w = std::abs(c.scale[0]), h = std::abs(c.scale[1]);
    float whole[4] = {c.middle[0] - w, c.middle[1] - h, c.middle[0] + w, c.middle[1] + h};
    float left = whole[2], top = whole[3], right = whole[0], bottom = whole[1];
    int behind = 0;
    for (int i = 0; i < 8; i++) {
        float y = i & 1 ? 0.5f : -kReach;
        float spread = i & 1 ? 0.5f : 2.5f;
        Vec3 corner = s.foot + s.x * ((s.half[0] + spread) * (i & 2 ? 1.0f : -1.0f)) +
                      s.z * ((s.half[1] + spread) * (i & 4 ? 1.0f : -1.0f)) + Vec3{0, y, 0} - c.place;
        float away = -Dot(corner, c.back);
        if (away < 0.1f) {
            behind++;
            continue;
        }
        float px = c.middle[0] + c.scale[0] * Dot(corner, c.right) / (c.wide * away);
        float py = c.middle[1] + c.scale[1] * Dot(corner, c.up) / (c.high * away);
        left = std::min(left, px), right = std::max(right, px);
        top = std::min(top, py), bottom = std::max(bottom, py);
    }
    if (behind == 8) return false;
    if (behind) {
        std::copy(whole, whole + 4, rect);
        return true;
    }
    rect[0] = std::max(left, whole[0]), rect[1] = std::max(top, whole[1]);
    rect[2] = std::min(right, whole[2]), rect[3] = std::min(bottom, whole[3]);
    return rect[0] < rect[2] && rect[1] < rect[3];
}

bool Make(const Camera& c, uint32_t drawing, Shadow& out) {
    uint32_t box = BoxOf(drawing);
    if (!box) return false;
    Standing s = Stand(drawing, box);
    Vec3 from = c.place - s.foot;
    float distance = std::sqrt(Dot(from, from));
    if (!(distance < kFar) || s.y[1] < 0.3f || !Bounds(c, s, out.rect)) return false;

    Vec3 across = c.right * (c.wide / c.scale[0]), down = c.up * (c.high / c.scale[1]);
    Vec3 ahead = c.back * -1 - across * c.middle[0] - down * c.middle[1];
    const Vec3* axes[3] = {&s.x, &s.y, &s.z};
    for (int i = 0; i < 3; i++) {
        out.across[i] = Dot(across, *axes[i]);
        out.down[i] = Dot(down, *axes[i]);
        out.ahead[i] = Dot(ahead, *axes[i]);
        out.origin[i] = Dot(from, *axes[i]);
        out.up[i] = (*axes[i])[1];
    }
    out.depth_scale = c.depth_scale;
    out.depth_offset = c.depth_offset;
    out.darkness = kDarkest * std::clamp((kFar - distance) / (kFar - kFadeFrom), 0.0f, 1.0f);
    out.reach = kReach;
    std::copy(s.half, s.half + 2, out.half);
    return true;
}

}  // namespace

// before each phase of the city, its bit in ebp
void CarShadows(X86Context& ctx, uint8_t*) {
    if (ctx.ebp == kLastPhase) g_models.clear();
    if (ctx.ebp != kCarPhase || !effects::g_car_shadows) return;
    uint32_t cars = R32(R32(kParts) + kCarPart * 4);
    if (!cars || !G<uint8_t>(cars + kPartOn)) return;
    Camera camera = ReadCamera();
    std::vector<Shadow> shadows;
    for (uint32_t group = R32(cars + kFirstGroup); group; group = R32(group + kNextGroup)) {
        for (uint32_t it = R32(group + kFirstDrawing); it; it = R32(it + kNextDrawing)) {
            Shadow s{};
            if (R32(it) != kCarDrawing || !Make(camera, it, s)) continue;
            shadows.push_back(s);
            g_models.push_back(R32(it + kModel));
        }
    }
    if (shadows.empty()) return;
    // the game writes some of its drawing as commands of the graphics chip, which the runtime reads at the next call
    CallGuest(ctx, kMakeSpace, {});
    d3d::Post(car_shadow::kCommand, reinterpret_cast<const float*>(shadows.data()), uint32_t(shadows.size()) * kFloats);
}

// the game's shadow of a car, thiscall of the car's model and two
X86_EXTERN_FUNC(__imp__sub_00106E30);
X86_FUNC(sub_00106E30) {
    if (std::find(g_models.begin(), g_models.end(), ctx.ecx) != g_models.end()) return Return(ctx, 0, 2);
    __imp__sub_00106E30(ctx, base);
}

namespace car_shadow {

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    gpu::TargetBase* picture = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    if (!picture || !depth || picture->w != depth->w || picture->h != depth->h) return;
    gpu::Picture* read = context.ReadTarget(*depth);
    if (!read) return;
    float scale_x = float(picture->w) / float(picture->gw), scale_y = float(picture->h) / float(picture->gh);
    for (uint32_t i = 0; i + kFloats <= count; i += kFloats) {
        Shadow s;
        std::memcpy(&s, values + i, sizeof(s));
        s.pixel[0] = 1 / scale_x;
        s.pixel[1] = 1 / scale_y;
        gpu::PassInfo pass{.hlsl = kHlsl, .in = {read}, .constants = &s, .bytes = kConstants};
        pass.blend = gpu::PassBlend::Multiply;
        pass.rect[0] = std::max(0, int(s.rect[0] * scale_x));
        pass.rect[1] = std::max(0, int(s.rect[1] * scale_y));
        pass.rect[2] = std::min(int(picture->w), int(std::ceil(s.rect[2] * scale_x)));
        pass.rect[3] = std::min(int(picture->h), int(std::ceil(s.rect[3] * scale_y)));
        if (pass.rect[0] < pass.rect[2] && pass.rect[1] < pass.rect[3]) context.RunPass(pass, *picture);
    }
}

}  // namespace car_shadow
