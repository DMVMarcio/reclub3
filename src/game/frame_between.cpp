#include "game/frame_between.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <utility>

#include "app/app.h"
#include "common/frame_generation.h"
#include "game/frame_time.h"
#include "game/frame_ways.h"
#include "gpu/backend_common.h"
#include "upscale/dlss_frames.h"
#include "upscale/dlss_pictures.h"
#include "upscale/fsr3_frames.h"
#include "xdk/d3d8.h"

namespace {

const char* const kHlsl = R"(
Texture2D<float4> picture : register(t0);
SamplerState smooth : register(s0);
cbuffer B : register(b1) { float2 part; float2 unused; };  // a pixel of the smaller one, of the whole
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 at = float2((id << 1) & 2, id & 2);
    return float4(at * float2(2, -2) + float2(-1, 1), 0, 1);
}
float depth(float4 p : SV_Position) : SV_Target { return picture.Load(int3(p.xy, 0)).r; }
float4 colour(float4 p : SV_Position) : SV_Target { return float4(saturate(picture.Load(int3(p.xy, 0)).rgb), 1); }
// of a larger one: all of its pixels, two by two
float4 smaller(float4 p : SV_Position) : SV_Target {
    float2 size;
    picture.GetDimensions(size.x, size.y);
    float2 texels = size * part;
    int2 n = clamp(int2(ceil(texels / 2)), 1, 4);
    float3 sum = 0;
    for (int y = 0; y < n.y; y++)
        for (int x = 0; x < n.x; x++)
            sum += picture.SampleLevel(smooth, (floor(p.xy) + (float2(x, y) + 0.5) / n) * part, 0).rgb;
    return float4(saturate(sum / (n.x * n.y)), 1);
}
Texture2D<float4> scene : register(t1);
// where the display is: the picture is no longer the scene's
float display(float4 p : SV_Position) : SV_Target {
    float3 other = abs(picture.Load(int3(p.xy, 0)).rgb - scene.Load(int3(p.xy, 0)).rgb);
    return any(other > 1.5 / 255);
}
)";
constexpr DXGI_FORMAT kColour = DXGI_FORMAT_R8G8B8A8_UNORM;

gpu::Picture *g_depth = nullptr, *g_scene = nullptr, *g_shown = nullptr, *g_display = nullptr, *g_vehicles = nullptr;
std::array<gpu::Picture*, gpu::MadePictures::kMost> g_between{};
temporal::Frame g_frame{};  // told by Take
bool g_told = false;        // for the present to come
bool g_second = false;      // of the two frames that become three, the one not shown itself
bool g_library = false;     // DLSS shows the frames, not the renderer
bool g_dlss = false;        // DLSS makes the pictures, and the renderer shows them
dlss_frames::Camera g_camera{};
bool g_by_pictures = false;  // on Vulkan DLSS can do the second alone
uint64_t g_last = 0;         // the present the last scene was for
std::chrono::steady_clock::time_point g_time;

// Decides for Automatic. Render thread, once a frame
class Need {
public:
    bool Now(bool always) {
        const auto now = std::chrono::steady_clock::now();
        const float since = std::chrono::duration<float>(now - std::exchange(last_, now)).count();
        if (always) return working_ = true;
        const float rate = float(app::RefreshRate());
        if (rate <= 0) return working_ = false;
        if (since > 0.25f) return working_;  // loading
        length_ += (since - length_) * 0.05f;
        held_ += since;
        if (held_ < kSettles) return working_;
        const float share = 1 / std::max(length_, 1e-4f) / rate;  // of the monitor's frames that are the game's own
        if (!working_) {
            if (share >= kEnough) return false;
            // the last rest was a trial that failed: the next one is later
            wait_ = held_ < kSettles * 2 ? std::min(wait_ * 4, 900.0f) : kFirstTrial;
            Turn(true);
        } else if (share >= 0.9f) {
            Turn(false);
        } else if (app::Get().vsync && std::abs(share - 1 / frame_generation::Multiplier()) < 0.04f && held_ > wait_ &&
                   gpu::g_frame_pairs_busy < 700 / rate) {
            // held to a part of the monitor's pictures, and the graphics card has time to spare: perhaps the game
            // could do without
            Turn(false);
        }
        return working_;
    }

private:
    static constexpr float kSettles = 1.5f, kFirstTrial = 8, kEnough = 0.72f;
    void Turn(bool on) { working_ = on, held_ = 0; }

    std::chrono::steady_clock::time_point last_{};
    float length_ = 1 / 60.0f, held_ = 0, wait_ = kFirstTrial;
    bool working_ = false;
};
Need g_need;

// Where the renderer puts the picture in the window, which DLSS takes whole
struct Placed {
    temporal::Size size;
    dlss_frames::Place at;
};
Placed InWindow() {
    RECT rc{};
    GetClientRect(static_cast<HWND>(app::Window()), &rc);
    const float w = float(std::max(rc.right, 1L)), h = float(std::max(rc.bottom, 1L)), aspect = app::FrameAspect();
    const float wide = std::min(w, h * aspect), high = wide / aspect;
    return {{uint32_t(std::lround(wide)), uint32_t(std::lround(high))},
            {uint32_t(std::lround((w - wide) / 2)), uint32_t(std::lround((h - high) / 2))}};
}

// The size of the picture on the screen where more is drawn than fits there: a picture made is not to cost four times
temporal::Size Shown(uint32_t w, uint32_t h) {
    if (g_library) return InWindow().size;
    const app::Mode out = app::CachedOutput();
    const float part = out.height ? std::min(1.0f, float(out.height) / float(h)) : 1.0f;
    return {uint32_t(std::lround(float(w) * part)), uint32_t(std::lround(float(h) * part))};
}

bool Copy(gpu::RenderContext& context, gpu::Picture& from, gpu::Picture& to) {
    const float part[4] = {1 / float(to.w), 1 / float(to.h)};
    return context.RunPass({.hlsl = kHlsl,
                            .ps = from.w == to.w && from.h == to.h ? "colour" : "smaller",
                            .in = {&from},
                            .constants = part,
                            .bytes = sizeof(part)},
                           to);
}

using Rows = float[4][4];  // for vectors from the left

void Times(const Rows& a, const Rows& b, Rows& out) {
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            out[i][j] = 0;
            for (int k = 0; k < 4; k++) out[i][j] += a[i][k] * b[k][j];
        }
}

// places seen by a camera to the screen, and back
struct Lens {
    Rows to, from;
    Lens(float wide, float high, float scale, float offset)
        : to{{1 / wide, 0, 0, 0}, {0, 1 / high, 0, 0}, {0, 0, scale - 1, -1}, {0, 0, offset, 0}},
          from{{wide, 0, 0, 0}, {0, high, 0, 0}, {0, 0, 0, 1 / offset}, {0, 0, -1, (scale - 1) / offset}} {}
};

dlss_frames::Camera CameraOf(const frame_between::Scene& s) {
    const Lens now(s.view.wide, s.view.high, s.view.depth_scale, s.view.depth_offset),
        before(s.movement.wide, s.movement.high, s.view.depth_scale, s.view.depth_offset);
    // the city stands still: from places seen now to it, and to places seen before. Turned and moved alone, so back is
    // the same the other way around
    const auto turned = [](const float (&m)[3][4], Rows& there, Rows& back) {
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 3; j++) there[j][i] = back[i][j] = m[i][j];
            there[i][3] = back[i][3] = 0;
            there[3][i] = m[i][3];
            back[3][i] = -(m[0][3] * m[0][i] + m[1][3] * m[1][i] + m[2][3] * m[2][i]);
        }
        there[3][3] = back[3][3] = 1;
    };
    Rows to_city, from_city, to_before, from_before, a, b;
    turned(s.bodies[0].own, to_city, from_city);
    turned(s.bodies[0].before, to_before, from_before);
    dlss_frames::Camera out{};
    std::memcpy(out.to_clip, now.to, sizeof(Rows));
    std::memcpy(out.from_clip, now.from, sizeof(Rows));
    Times(now.from, to_city, a);
    Times(a, to_before, b);
    Times(b, before.to, out.to_last_clip);
    Times(before.from, from_before, a);
    Times(a, from_city, b);
    Times(b, now.to, out.from_last_clip);
    for (int i = 0; i < 3; i++) {
        out.right[i] = s.bodies[0].own[i][0];
        out.up[i] = s.bodies[0].own[i][1];
        out.forward[i] = -s.bodies[0].own[i][2];
    }
    out.aspect = s.view.wide / s.view.high;
    return out;
}

gpu::MadePictures MakeWithDlss(gpu::RenderContext& context, temporal::Size to) {
    dlss_pictures::Pictures p{.count = std::max(frame_generation::Pictures(), 1u)};
    const float steps = float(p.count + 1);
    gpu::MadePictures out{.count = p.count, .frame_after = float(p.count) / steps};
    for (uint32_t i = 0; i < p.count; i++) {
        if (!view::Ensure(context, g_between[i], to.w, to.h, kColour)) return {};
        p.between[i] = temporal::PictureOf(context, *g_between[i], true);
        out.made[i] = {g_between[i], float(i) / steps};
    }
    p.scene = temporal::PictureOf(context, *g_scene, false);
    p.shown = temporal::PictureOf(context, *g_shown, false);
    p.display = temporal::PictureOf(context, *g_display, false);
    g_frame.depth = temporal::PictureOf(context, *g_depth, false);
    g_frame.list = temporal::ListOf(context);
    const bool made = dlss_pictures::Make(g_frame, g_camera, p);
    context.NativeDone();
    if (!made) frame_generation::g_dlss = false;
    return made && !g_frame.reset ? out : gpu::MadePictures{};
}

}  // namespace

namespace frame_between {

void GameFrame() {
    const float number = std::bit_cast<float>(dlss_frames::GameFrame());
    d3d::Post(scene::kFrameNumber, &number, 1);
}

void Drawing(const float* number) { dlss_frames::Drawing(std::bit_cast<uint32_t>(*number)); }

bool Wanted() { return frame_generation::g_working; }

void Take(gpu::RenderContext& context, const Scene& s) {
    frame_time::Pass pass(context, frame_parts::kFrameGeneration);
    const uint32_t w = s.motion->w, h = s.motion->h;
    const temporal::Size to = Shown(s.picture.w, s.picture.h);
    if (!view::Ensure(context, g_depth, w, h, DXGI_FORMAT_R32_FLOAT) ||
        !view::Ensure(context, g_vehicles, (w + 3) / 4, (h + 3) / 4, DXGI_FORMAT_R16G16B16A16_FLOAT) ||
        !view::Ensure(context, g_scene, to.w, to.h, kColour)) {
        return;
    }
    gpu::Picture* finished = context.ReadTarget(s.picture);
    if (!finished || !Copy(context, *finished, *g_scene)) return;
    const bool deep =
        g_library || g_dlss
            ? context.RunPass({.hlsl = kHlsl, .ps = "depth", .in = {s.depth}}, *g_depth)
            : frame_ways::Apart(context, *s.depth, s.view, s.jitter, s.movement, s.bodies[0], *s.motion, *g_depth) &&
                  frame_ways::Settle(context, *s.depth, s.view, s.jitter, s.movement, s.bodies, *g_vehicles, *s.motion);
    if (!deep) return;
    const temporal::Device device = temporal::DeviceOf(context);
    if (!device) return;
    const auto now = std::chrono::steady_clock::now();
    const float since = std::chrono::duration<float, std::milli>(now - std::exchange(g_time, now)).count();
    const uint64_t present = context.Presents();
    g_frame = {.device = device,
               .list = temporal::ListOf(context),
               .colour = temporal::PictureOf(context, *g_scene, false),
               .depth = temporal::PictureOf(context, *g_depth, false),
               .motion = temporal::PictureOf(context, *s.motion, false),
               .from = {w, h},
               .to = to,
               .jitter = {s.jitter[0], s.jitter[1]},
               .nearest = s.view.depth_offset / s.view.depth_scale,
               .farthest = s.view.depth_offset / (s.view.depth_scale - 1),
               .fov = 2 * std::atan(s.view.high),
               .milliseconds = std::clamp(since, 1.0f, 200.0f),
               .reset = s.movement.cut != 0 || std::exchange(g_last, present) + 1 != present};
    if (g_library || g_dlss) g_camera = CameraOf(s);
    if (g_library) dlss_frames::Scene(g_frame, g_camera);
    g_told = g_library || g_dlss || fsr3_frames::Prepare(g_frame);
    context.NativeDone();
}

gpu::MadePictures Make(gpu::RenderContext& context, gpu::Picture& shown) {
    const temporal::Size to = Shown(shown.w, shown.h);
    const bool second = std::exchange(g_second, false);
    if (!std::exchange(g_told, false) || !(to == g_frame.to)) return {};
    frame_time::Pass pass(context, frame_parts::kFrameGeneration);
    if (!view::Ensure(context, g_shown, to.w, to.h, kColour) || !Copy(context, shown, *g_shown)) return {};
    if (g_library || g_dlss) {
        if (!view::Ensure(context, g_display, to.w, to.h, DXGI_FORMAT_R8_UNORM) ||
            !context.RunPass({.hlsl = kHlsl, .ps = "display", .in = {g_shown, g_scene}}, *g_display))
            return {};
        if (g_dlss) return MakeWithDlss(context, to);
        const temporal::Picture display = temporal::PictureOf(context, *g_display, false);
        g_frame.colour = temporal::PictureOf(context, *g_scene, false);
        g_frame.list = temporal::ListOf(context);
        dlss_frames::Shown(g_frame, display, InWindow().at);
        context.NativeDone();
        return {};
    }
    // At 1.5X two frames become three pictures, at thirds of their time: 2/3, 4/3 and the second frame. The first frame
    // is not one of them
    const uint32_t pictures = frame_generation::Pictures(), steps = pictures ? pictures + 1 : 3;
    fsr3_frames::Pictures p{.count = steps - 1};
    gpu::MadePictures out{.frame_after = float(steps - 1) / float(steps), .frame_shown = pictures || second};
    for (uint32_t i = 0; i < p.count; i++) {
        if (!pictures && (i == 0) != second) continue;
        if (!view::Ensure(context, g_between[i], to.w, to.h, kColour)) return {};
        p.between[i] = temporal::PictureOf(context, *g_between[i], true);
        out.made[out.count++] = {g_between[i], float(i) / float(steps)};
    }
    p.scene = temporal::PictureOf(context, *g_scene, false);
    p.shown = temporal::PictureOf(context, *g_shown, false);
    // the list may be another since the scene
    g_frame.list = temporal::ListOf(context);
    const bool made = fsr3_frames::Make(g_frame, p);
    context.NativeDone();
    if (!made || g_frame.reset) return {};
    g_second = !pictures && !second;
    return out;
}

void Settings() {
    const frame_generation::Mode mode = frame_generation::Usable();
    float rows[12];
    // DLSS takes no HDR10 made as ours is, nor sees the colours changed after it
    const bool dlss = mode != frame_generation::kOff && frame_generation::UsableMethod() == frame_generation::kDlss;
    g_dlss = dlss && g_by_pictures;
    g_library = dlss && !g_by_pictures && !(app::Get().hdr_output && gpu::HdrOn()) && !gpu::FrameColour(rows);
    gpu::g_frame_presenter = g_library ? dlss_frames::Presenter() : nullptr;
    if (g_library && !gpu::g_frame_presenter) g_library = frame_generation::g_dlss = false;  // not on this computer
    gpu::g_frame_pairs = mode != frame_generation::kOff && !g_library;
    frame_generation::g_working = mode != frame_generation::kOff && g_need.Now(mode == frame_generation::kAlways);
    if (const uint32_t most = g_by_pictures ? dlss_pictures::Most() : dlss_frames::Most())
        frame_generation::g_most = most;
    dlss_frames::Ask(frame_generation::g_working
                         ? std::clamp(frame_generation::g_pictures, 1u, frame_generation::g_most.load())
                         : 0);
}

void Reset(gpu::RenderContext& context) {
    g_depth = g_scene = g_shown = g_display = g_vehicles = nullptr;
    g_between = {};
    g_second = false;
    g_told = false;
    g_last = 0;
    fsr3_frames::Reset();
    dlss_pictures::Reset();
    const temporal::Device device = temporal::DeviceOf(context);
    frame_generation::g_available = fsr3_frames::Available(device);
    g_by_pictures = device.api == temporal::Device::Api::kVulkan;
    frame_generation::g_dlss = g_by_pictures ? dlss_pictures::Available(device) : dlss_frames::Available(device);
}

}  // namespace frame_between
