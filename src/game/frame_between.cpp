#include "game/frame_between.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

#include "app/app.h"
#include "common/frame_generation.h"
#include "game/frame_time.h"
#include "upscale/fsr3_frames.h"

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
)";
constexpr DXGI_FORMAT kColour = DXGI_FORMAT_R8G8B8A8_UNORM;

gpu::Picture *g_depth = nullptr, *g_scene = nullptr, *g_shown = nullptr, *g_between = nullptr;
temporal::Frame g_frame{};  // told by Take
bool g_told = false;        // for the present to come
uint64_t g_last = 0;        // the present the last scene was for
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
        } else if (app::Get().vsync && std::abs(share - 0.5f) < 0.04f && held_ > wait_ &&
                   gpu::g_frame_pairs_busy < 700 / rate) {
            // held to every other picture of the monitor, and the graphics card has time to spare: perhaps the game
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

ID3D12Resource* Resource(gpu::RenderContext& context, gpu::Picture& p, bool write) {
    return static_cast<ID3D12Resource*>(context.NativePicture(p, write));
}

// The size of the picture on the screen where more is drawn than fits there: a picture made is not to cost four times
temporal::Size Shown(uint32_t w, uint32_t h) {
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

}  // namespace

namespace frame_between {

bool Wanted() { return frame_generation::g_working; }

void Take(gpu::RenderContext& context, const Scene& s) {
    frame_time::Pass pass(context, frame_parts::kFrameGeneration);
    const uint32_t w = s.motion->w, h = s.motion->h;
    const temporal::Size to = Shown(s.picture.w, s.picture.h);
    if (!view::Ensure(context, g_depth, w, h, DXGI_FORMAT_R32_FLOAT) ||
        !view::Ensure(context, g_scene, to.w, to.h, kColour)) {
        return;
    }
    gpu::Picture* finished = context.ReadTarget(s.picture);
    if (!finished || !Copy(context, *finished, *g_scene) ||
        !context.RunPass({.hlsl = kHlsl, .ps = "depth", .in = {s.depth}}, *g_depth)) {
        return;
    }
    const auto native = context.Native();
    if (!native.list) return;
    const auto now = std::chrono::steady_clock::now();
    const float since = std::chrono::duration<float, std::milli>(now - std::exchange(g_time, now)).count();
    const uint64_t present = context.Presents();
    g_frame = {.device = static_cast<ID3D12Device*>(native.device),
               .list = static_cast<ID3D12GraphicsCommandList*>(native.list),
               .depth = Resource(context, *g_depth, false),
               .motion = Resource(context, *s.motion, false),
               .from = {w, h},
               .to = to,
               .jitter = {s.jitter[0], s.jitter[1]},
               .nearest = s.view.depth_offset / s.view.depth_scale,
               .farthest = s.view.depth_offset / (s.view.depth_scale - 1),
               .fov = 2 * std::atan(s.view.high),
               .milliseconds = std::clamp(since, 1.0f, 200.0f),
               .reset = s.cut || std::exchange(g_last, present) + 1 != present};
    g_told = fsr3_frames::Prepare(g_frame);
    context.NativeDone();
}

gpu::Picture* Make(gpu::RenderContext& context, gpu::Picture& shown) {
    const temporal::Size to = Shown(shown.w, shown.h);
    if (!std::exchange(g_told, false) || !(to == g_frame.to)) return nullptr;
    frame_time::Pass pass(context, frame_parts::kFrameGeneration);
    if (!view::Ensure(context, g_shown, to.w, to.h, kColour) ||
        !view::Ensure(context, g_between, to.w, to.h, kColour) || !Copy(context, shown, *g_shown)) {
        return nullptr;
    }
    // the list may be another since the scene
    g_frame.list = static_cast<ID3D12GraphicsCommandList*>(context.Native().list);
    const bool made = fsr3_frames::Make(g_frame, {.scene = Resource(context, *g_scene, false),
                                                  .shown = Resource(context, *g_shown, false),
                                                  .between = Resource(context, *g_between, true)});
    context.NativeDone();
    return made && !g_frame.reset ? g_between : nullptr;
}

void Settings() {
    const frame_generation::Mode mode = frame_generation::Usable();
    gpu::g_frame_pairs = mode != frame_generation::kOff;
    frame_generation::g_working = mode != frame_generation::kOff && g_need.Now(mode == frame_generation::kAlways);
}

void Reset(gpu::RenderContext& context) {
    g_depth = g_scene = g_shown = g_between = nullptr;
    g_told = false;
    g_last = 0;
    fsr3_frames::Reset();
    frame_generation::g_available = fsr3_frames::Available(static_cast<ID3D12Device*>(context.Native().device));
}

}  // namespace frame_between
