// Between the two hooks of src/game/scene.cpp everything the game draws into its picture and its depth goes into smaller
// copies of them, which the render hooks pick: the city, its cars, our own passes, smoke and rain. Then the smaller
// picture is enlarged over the game's own one, and the display and the menus are drawn at the full size as ever.
// picture_look.cpp works on that copy too, at the full size where nothing is enlarged.
//
// FSR 3 and DLSS gather the detail of several frames. Each is drawn moved by a part of a pixel, always another, and they
// are told by how much, how far each pixel is and where what it shows was in the last frame. Smoke, rain and sparks have
// no depth and no place to have been in: the picture is kept from before them, and where it differs from the finished one
// the last frames count for less.
#include "game/scene_pass.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <utility>

#include "common/picture_look.h"
#include "common/upscaling.h"
#include "game/depth_blur.h"
#include "game/frame_between.h"
#include "game/frame_time.h"
#include "game/lens_drops.h"
#include "game/motion.h"
#include "game/motion_blur.h"
#include "game/picture_look.h"
#include "game/view.h"
#include "game/wet_road.h"
#include "gpu/state.h"
#include "upscale/dlss.h"
#include "upscale/fsr1.h"
#include "upscale/fsr3.h"
#include "xdk/d3d8.h"

namespace {

constexpr uint32_t kFloats = sizeof(scene::Camera) / sizeof(float);
constexpr float kPhases = 8;  // places in a pixel a frame is moved to, for each pixel of the whole picture in it

const char* const kHlsl = R"(
Texture2D<float4> picture : register(t0);
Texture2D<float4> scene : register(t1);
SamplerState smooth : register(s0);
float4 vs(uint id : SV_VertexID, out float2 at : TEXCOORD0) : SV_Position {
    at = float2((id << 1) & 2, id & 2);
    return float4(at * float2(2, -2) + float2(-1, 1), 0, 1);
}
float4 shrink(float4 p : SV_Position, float2 at : TEXCOORD0) : SV_Target { return picture.SampleLevel(smooth, at, 0); }
float4 same(float4 p : SV_Position) : SV_Target { return picture.Load(int3(p.xy, 0)); }
float4 copy(float4 p : SV_Position) : SV_Target { return saturate(picture.Load(int3(p.xy, 0))); }
float4 keep(float4 p : SV_Position) : SV_Target { return picture.Load(int3(p.xy, 0)); }
float depth(float4 p : SV_Position) : SV_Target { return picture.Load(int3(p.xy, 0)).r; }
float none(float4 p : SV_Position) : SV_Target { return 0; }
// Drops and sparks are thin and quick, and smoke over a wall that goes by is not to pull it along
float passing(float4 p : SV_Position) : SV_Target {
    float3 off = abs(picture.Load(int3(p.xy, 0)).rgb - scene.Load(int3(p.xy, 0)).rgb);
    return min(saturate(max(off.r, max(off.g, off.b)) - 0.015) * 4, 0.85);
}
// the game keeps how wet the road is, and how much glows, in alpha
float4 show(float4 p : SV_Position, float2 at : TEXCOORD0) : SV_Target {
    return float4(saturate(picture.Load(int3(p.xy, 0)).rgb), scene.SampleLevel(smooth, at, 0).a);
}
)";

// what goes with the end of a view
struct Closing {
    depth_blur::Focus focus;
    lens_drops::Water water;
    motion::Movement movement;  // and its bodies after it
};

struct Open {
    uint32_t picture = 0, depth = 0;  // the game's surfaces, 0 while the scene is not being drawn
    view::View view;
    float jitter[2] = {};
    bool whole = false;    // the view is all of the picture
    bool gathers = false;  // for FSR 3 or DLSS
};
Open g_open;
uint32_t g_method = upscaling::kOff, g_quality = 0;  // the targets are made for
bool g_hdr = false;                                  // the same: with room past white

gpu::Picture *g_depth = nullptr, *g_motion = nullptr, *g_road_ways = nullptr, *g_large = nullptr, *g_solid = nullptr,
             *g_passing = nullptr;
bool g_kept = false;  // g_solid is of this view
uint64_t g_last = 0;  // the present the last frame gathered went to
uint32_t g_phase = 0;
std::chrono::steady_clock::time_point g_time;

thread_local bool g_drawing = false;   // the scene, on the game's thread
thread_local bool g_enlarged = false;  // the draw under way will be
thread_local std::array<uint32_t, 4> g_bias{};
thread_local scene::Camera g_camera;  // at its end the game may have another in use

bool Gathers() { return g_method == upscaling::kFsr3 || g_method == upscaling::kDlss; }
float Fraction() { return g_method == upscaling::kOff ? 1 : upscaling::kFractions[g_quality]; }

bool Place(const gpu::TargetBase& target, view::View& view, fsr1::Rect& rect) {
    int32_t r[4];
    if (!view::Fit(view, target, r)) return false;
    rect = {r[0], r[1], r[2], r[3]};
    return true;
}

// in 0 to 1, evenly spread whatever the count
float Halton(uint32_t i, uint32_t base) {
    float f = 1, r = 0;
    for (; i; i /= base) {
        f /= float(base);
        r += f * float(i % base);
    }
    return r;
}

float Milliseconds() {
    auto now = std::chrono::steady_clock::now();
    std::chrono::duration<float, std::milli> since = now - std::exchange(g_time, now);
    return std::clamp(since.count(), 1.0f, 200.0f);
}

// false when the picture is to be enlarged by itself after all
bool Gather(gpu::RenderContext& context, gpu::TargetBase& smaller, gpu::Picture& picture, gpu::Picture& far_near,
            const view::View& fitted, gpu::TargetBase& whole, const fsr1::Rect& place,
            const motion::Movement& movement) {
    uint32_t w = smaller.w, h = smaller.h;
    if (!view::Ensure(context, g_depth, w, h, DXGI_FORMAT_R32_FLOAT) ||
        !view::Ensure(context, g_large, whole.w, whole.h, DXGI_FORMAT_R16G16B16A16_FLOAT)) {
        return false;
    }
    if (!context.RunPass({.hlsl = kHlsl, .ps = "depth", .in = {&far_near}}, *g_depth)) return false;

    auto native = context.Native();
    if (!native.list) return false;
    uint64_t present = context.Presents();
    auto resource = [&](gpu::Picture& p, bool write) {
        return static_cast<ID3D12Resource*>(context.NativePicture(p, write));
    };
    temporal::Frame frame{.device = static_cast<ID3D12Device*>(native.device),
                          .list = static_cast<ID3D12GraphicsCommandList*>(native.list),
                          .colour = resource(picture, false),
                          .depth = resource(*g_depth, false),
                          .motion = resource(*g_motion, false),
                          .passing = resource(*g_passing, false),
                          .output = resource(*g_large, true),
                          .from = {w, h},
                          .to = {whole.w, whole.h},
                          .jitter = {g_open.jitter[0], g_open.jitter[1]},
                          .nearest = fitted.depth_offset / fitted.depth_scale,
                          .farthest = fitted.depth_offset / (fitted.depth_scale - 1),
                          .fov = 2 * std::atan(fitted.high),
                          .milliseconds = Milliseconds(),
                          .reset = movement.cut != 0 || std::exchange(g_last, present) + 1 != present};
    bool done = g_method == upscaling::kDlss ? dlss::Upscale(frame) : fsr3::Upscale(frame);
    context.NativeDone();
    if (!done) return false;
    return context.RunPass({.hlsl = kHlsl,
                            .ps = "show",
                            .in = {g_large, &picture},
                            .rect = {place.left, place.top, place.right, place.bottom}},
                           whole);
}

}  // namespace

namespace scene_pass {

bool Wanted() {
    return upscaling::Usable() != upscaling::kOff || picture_look::Wanted() || motion_blur::Wanted() ||
           depth_blur::Wanted() || lens_drops::Wanted() || frame_between::Wanted();
}

bool Drawing() { return g_drawing; }

void SendBegin(const scene::Camera& camera) {
    d3d::Post(scene::kSceneBegin, reinterpret_cast<const float*>(&camera), kFloats);
    g_drawing = true;
    g_camera = camera;
}

void SendSolid() {
    if (upscaling::Usable() > upscaling::kFsr1) d3d::Post(scene::kSolid);
}

void SendEnd() {
    g_drawing = false;
    Closing closing{.focus = depth_blur::Of(g_camera), .water = lens_drops::Of(g_camera)};
    constexpr size_t kBefore = offsetof(Closing, movement) / sizeof(float);
    std::vector<float> values(kBefore), movement = motion::Of(g_camera);
    std::memcpy(values.data(), &closing, kBefore * sizeof(float));
    values.insert(values.end(), movement.begin(), movement.end());
    d3d::Post(scene::kSceneEnd, values.data(), uint32_t(values.size()));
}

void BeforeDraw(gpu::State& state) {
    g_enlarged = g_drawing && upscaling::Usable() != upscaling::kOff;
    if (!g_enlarged) return;
    // smoothed over several frames there is room for a level more, as AMD and NVIDIA ask for
    bool gathers = upscaling::Usable() > upscaling::kFsr1;
    uint32_t quality = std::min(upscaling::g_quality, uint32_t(std::size(upscaling::kFractions)) - 1);
    float bias = std::log2(upscaling::kFractions[quality]) - (gathers ? 1.0f : 0.0f);
    for (size_t i = 0; i < g_bias.size(); i++) {
        uint32_t& kept = state.tss[i][gpu::kTssMipLodBias];
        g_bias[i] = kept;
        float value;
        std::memcpy(&value, &kept, sizeof(value));
        value += bias;
        std::memcpy(&kept, &value, sizeof(value));
    }
}

void AfterDraw(gpu::State& state) {
    if (!g_enlarged) return;
    for (size_t i = 0; i < g_bias.size(); i++) state.tss[i][gpu::kTssMipLodBias] = g_bias[i];
}

void Begin(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    if (count != kFloats) return;
    gpu::TargetBase* whole = context.FindTarget(state.rt, false);
    gpu::Picture* picture = whole ? context.ReadTarget(*whole) : nullptr;
    if (!picture) return;
    scene::Camera camera;
    std::memcpy(&camera, values, sizeof(camera));
    g_kept = false;
    g_open = {.picture = state.rt.data, .depth = state.zs.data, .view = view::Of(camera)};
    // two players have half of the picture each, and one history would hold them both
    view::View fitted = g_open.view;
    fsr1::Rect place{};
    g_open.whole = Place(*whole, fitted, place) && place.right - place.left + 2 >= int32_t(whole->w) &&
                   place.bottom - place.top + 2 >= int32_t(whole->h);
    g_open.gathers = Gathers() && g_open.whole;
    if (g_open.gathers) {
        uint32_t phases = uint32_t(std::ceil(kPhases / (Fraction() * Fraction())));
        g_phase = g_phase % phases + 1;
        g_open.jitter[0] = Halton(g_phase, 2) - 0.5f;
        g_open.jitter[1] = Halton(g_phase, 3) - 0.5f;
    }
    view::Move(g_open.jitter);
    // what was cleared, or left for the sky to cover
    gpu::TargetBase* smaller = context.FindTarget(state.rt, false);
    if (smaller) context.RunPass({.hlsl = kHlsl, .ps = "shrink", .in = {picture}}, *smaller);
}

void KeepSolid(gpu::RenderContext& context, const gpu::State& state) {
    if (!g_open.gathers) return;
    gpu::TargetBase* smaller = context.FindTarget(state.rt, false);
    gpu::Picture* picture = smaller ? context.ReadTarget(*smaller) : nullptr;
    g_kept = picture && view::Ensure(context, g_solid, smaller->w, smaller->h, picture->fmt) &&
             context.RunPass({.hlsl = kHlsl, .ps = "keep", .in = {picture}}, *g_solid);
}

void End(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    Closing closing;
    constexpr uint32_t kHead = sizeof(closing) / sizeof(float), kBefore = kHead - motion::kMovementFloats;
    if (!g_open.picture || count < kHead) return;
    std::memcpy(&closing, values, sizeof(closing));
    constexpr float kStill[2] = {};  // what follows takes the movement from g_open
    view::Move(kStill);
    const motion::Movement& movement = closing.movement;
    gpu::TargetBase* smaller = context.FindTarget(state.rt, false);
    gpu::TargetBase* depth = context.FindTarget(state.zs, true);
    gpu::Picture* picture = smaller ? context.ReadTarget(*smaller) : nullptr;
    gpu::Picture* far_near = depth ? context.ReadTarget(*depth) : nullptr;
    view::View fitted = g_open.view, unused = g_open.view;
    fsr1::Rect part{}, place{};
    bool fits = picture && Place(*smaller, fitted, part);
    g_open.picture = 0;  // the whole one from here on
    gpu::TargetBase* whole = context.FindTarget(state.rt, false);
    if (fits && whole && Place(*whole, unused, place)) {
        bool same = depth && depth->w == smaller->w && depth->h == smaller->h;
        const auto* bodies = reinterpret_cast<const motion::Body*>(values + kHead);
        const bool sent = count == kBefore + motion::Floats(movement);
        const bool seen = far_near && same && sent;
        using frame_time::Pass;
        if (g_open.gathers) {
            Pass pass(context, frame_parts::kUpscaling);
            const bool made =
                view::Ensure(context, g_passing, smaller->w, smaller->h, DXGI_FORMAT_R8_UNORM) &&
                context.RunPass(
                    {.hlsl = kHlsl, .ps = g_kept ? "passing" : "none", .in = {picture, g_kept ? g_solid : nullptr}},
                    *g_passing);
            if (!made) g_open.gathers = false;
        }
        // the lens before the film: what is out of focus is still brighter than white
        if (closing.focus.strength > 0 && seen) {
            Pass pass(context, frame_parts::kReplayFocus);
            if (gpu::Picture* soft = depth_blur::Draw(context, *picture, *far_near, fitted, closing.focus))
                picture = soft;
        }
        // before it is enlarged: what does that expects colours that end at white
        if (picture_look::Wanted()) {
            Pass pass(context, frame_parts::kLook);
            if (gpu::Picture* finished = picture_look::Finish(context, *picture, &part.left)) picture = finished;
        }
        const bool blurs = movement.frames > 0;
        gpu::Picture* mirrored = wet_road::Mirrored();
        const bool between = frame_between::Wanted() && g_open.whole;
        bool moved = false;
        gpu::Picture* ways = nullptr;  // for the pictures made between two frames
        if ((g_open.gathers || blurs || between) && seen) {
            Pass pass(context, blurs            ? frame_parts::kMotionBlur
                               : g_open.gathers ? frame_parts::kUpscaling
                                                : frame_parts::kFrameGeneration);
            moved = view::Ensure(context, g_motion, depth->w, depth->h, DXGI_FORMAT_R16G16_FLOAT) &&
                    motion::Draw(context, *far_near, fitted, g_open.jitter, movement, bodies, *g_motion);
            ways = g_motion;
            if (moved && mirrored && (g_open.gathers || blurs)) {
                // pictures made between two frames move the road whole: with the reflections by themselves they tear it
                if (between)
                    ways = view::Ensure(context, g_road_ways, g_motion->w, g_motion->h, g_motion->fmt) &&
                                   context.RunPass({.hlsl = kHlsl, .ps = "same", .in = {g_motion}}, *g_road_ways)
                               ? g_road_ways
                               : nullptr;
                moved =
                    motion::Mirror(context, *far_near, fitted, g_open.jitter, movement, bodies, *mirrored, *g_motion);
            }
        }
        {
            Pass pass(context, g_method == upscaling::kOff ? frame_parts::kLook : frame_parts::kUpscaling);
            const bool gathered = g_open.gathers && moved &&
                                  Gather(context, *smaller, *picture, *far_near, fitted, *whole, place, movement);
            if (g_method == upscaling::kOff && smaller->w == whole->w && smaller->h == whole->h) {
                context.RunPass({.hlsl = kHlsl,
                                 .ps = "copy",
                                 .in = {picture},
                                 .rect = {place.left, place.top, place.right, place.bottom}},
                                *whole);
            } else if (!gathered) {
                fsr1::Draw(context, *picture, part, *whole, place);
            }
        }
        if (blurs && moved) {
            Pass pass(context, frame_parts::kMotionBlur);
            const auto* wheels = reinterpret_cast<const motion::Wheel*>(bodies + size_t(movement.bodies));
            motion_blur::Draw(context, *whole, &place.left, *far_near, *g_motion, fitted, movement, wheels);
        }
        {
            Pass pass(context, frame_parts::kLensDrops);
            lens_drops::Draw(context, *whole, &place.left, closing.water);
        }
        if (between && moved && ways)
            frame_between::Take(context, {far_near, ways, *whole, fitted, g_open.jitter, movement, bodies[0]});
        // the smoke that marks a tournament is drawn with the display, behind the buildings all the same
        gpu::TargetBase* behind = context.FindTarget(state.zs, true);
        if (far_near && same && behind && behind != depth) context.PutDepth(*far_near, *behind);
    }
    g_open = {};
}

bool Mine(uint32_t data) { return g_open.picture && (data == g_open.picture || data == g_open.depth); }

void MakeTarget(bool depth, float& scale, uint32_t& samples, DXGI_FORMAT& format) {
    scale *= Fraction();
    if (g_hdr && !depth) format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    if (Gathers()) samples = 1;  // the frames gathered smooth the edges
}

void Shift(float view[4], bool flat) {
    if (flat) return;
    view[0] += g_open.jitter[0];
    view[1] += g_open.jitter[1];
}

bool Changed() {
    uint32_t method = upscaling::Usable();
    uint32_t quality = std::min(upscaling::g_quality, uint32_t(std::size(upscaling::kFractions)) - 1);
    bool changed = g_method != method || (g_quality != quality && method != upscaling::kOff);
    changed |= g_hdr != picture_look::g_hdr;
    g_method = method;
    g_quality = quality;
    g_hdr = picture_look::g_hdr;
    return changed;
}

void Reset(gpu::RenderContext& context) {
    g_open = {};
    g_depth = g_motion = g_road_ways = g_large = g_solid = g_passing = nullptr;
    g_last = 0;
    picture_look::Reset();
    motion_blur::Reset();
    depth_blur::Reset();
    fsr1::Reset();
    fsr3::Reset();
    dlss::Reset();
    frame_between::Reset(context);
    auto* device = static_cast<ID3D12Device*>(context.Native().device);
    upscaling::g_available[upscaling::kFsr3] = fsr3::Available(device);
    upscaling::g_available[upscaling::kDlss] = dlss::Available(device);
}

}  // namespace scene_pass
