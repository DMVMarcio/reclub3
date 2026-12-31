// The console makes the glow in two pictures of 360 x 240: the frame made smaller, then drawn over the other one twenty
// times across and twenty down, moved a little and added with a weight each time. With the resolution raised that was
// half of what a frame of the original costs the graphics card. Here both pictures keep the console's size, for all that
// is in them ends up blurred, and one draw for each direction adds up the places a pixel takes from, rounded as each of
// the console's draws was.
#include "game/glow_blur.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "game/scene.h"
#include "gpu/texture.h"
#include "kernel/memory.h"
#include "xdk/d3d8.h"

using namespace kernel;

namespace {

// where sub_00042F00 goes on after a rectangle (0xE37D0) of the blur across and of the one down
constexpr uint32_t kAcross = 0x43253, kDown = 0x43392;
constexpr uint32_t kCount = 0x48;          // of the blur's rectangles, in the glow (ebx there); ebp counts them
constexpr uint32_t kMakeSpace = 0x416850;  // D3DDevice_MakeSpace: has the runtime read what the game wrote as commands
constexpr uint32_t kLinear = 2;            // D3DTEXF_LINEAR
constexpr uint32_t kMost = 32;
constexpr float kHalfPixel = 0.5f;  // of the console's, by which its rectangles are up and left of the picture

// a rectangle's arguments past the return address: x0, y0, x1, y1, z, u0, v0, u1, v1, colour
constexpr uint32_t kX0 = 4, kY0 = 8, kU0 = 0x18, kV0 = 0x1C, kColour = 0x28;  // all but z are whole numbers

struct Constants {
    float along[2];  // the blur's direction
    float taps;
    float point;                                  // the console read the nearest pixel, not between them
    std::array<std::array<float, 4>, kMost> tap;  // how far, the weight, and from where to where it is drawn, in pixels
};

const char* const kHlsl = R"(
cbuffer B : register(b1) { float2 along; float taps; float nearest; float4 tap[32]; };
Texture2D<float4> picture : register(t0);
SamplerState smooth : register(s0);
SamplerState sharp : register(s1);

float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 blur(float4 p : SV_Position) : SV_Target {
    float2 size;
    picture.GetDimensions(size.x, size.y);
    float4 sum = 0;
    for (int i = 0; i < int(taps); i++) {
        const float place = dot(p.xy, along);
        if (place < tap[i].z || place >= tap[i].w) continue;
        const float2 at = p.xy - along * tap[i].x;
        float4 here = nearest ? picture.SampleLevel(sharp, at / size, 0) : picture.SampleLevel(smooth, at / size, 0);
        sum += floor(here * float4(tap[i].yyy, 1) * 255 + 0.5) / 255;
    }
    return saturate(sum);
}
)";

std::vector<float> g_taps;  // the console's pixels moved and the weight of each

// render thread
constexpr uint32_t kMostHigh = 240;    // of its two pictures; the frame it takes from is higher
bool g_making = false;                 // between the first draw of the glow and the last
std::array<uint32_t, 2> g_pictures{};  // their memory

}  // namespace

namespace glow_blur {

bool Takes(X86Context& ctx) {
    const uint32_t from = R32(ctx.esp);
    if (from != kAcross && from != kDown) return false;
    const uint32_t count = R32(ctx.ebx + kCount), index = ctx.ebp;
    if (count < 2 || count > kMost || index >= count) return false;
    if (!index) g_taps = {from == kAcross ? 1.0f : 0.0f};
    if (g_taps.size() != 1 + index * 2) return false;
    // moved to the right or down the rectangle starts later, to the left or up its picture does
    const bool across = from == kAcross;
    g_taps.push_back(float(int32_t(R32(ctx.esp + (across ? kX0 : kY0)) - R32(ctx.esp + (across ? kU0 : kV0)))));
    g_taps.push_back(float(R32(ctx.esp + kColour) & 0xFF) / 255);
    if (index + 1 == count) {
        CallGuest(ctx, kMakeSpace, {});
        d3d::Post(scene::kGlowBlur, g_taps.data(), uint32_t(g_taps.size()));
    }
    return index != 0;  // the first one takes the game's states to the renderer, and leaves the rest of the target
}

void SendBegin(X86Context& ctx) {
    CallGuest(ctx, kMakeSpace, {});
    const float on = 1;
    d3d::Post(scene::kGlowPictures, &on, 1);
}

void SendEnd(X86Context& ctx) {
    CallGuest(ctx, kMakeSpace, {});
    d3d::Post(scene::kGlowPictures);
}

void Making(bool on) {
    g_making = on;
    g_pictures = {};
}

bool Mine(const gpu::Surface& surface) {
    if (!g_making) return false;
    uint32_t w = 0, h = 0;
    gpu::SurfaceSize(surface, w, h);
    if (h > kMostHigh) return false;
    const uint32_t data = mem::PhysicalFromVirtual(surface.data);
    if (!Reads(data)) g_pictures = {data, g_pictures[0]};
    return true;
}

bool Reads(uint32_t data) { return g_making && (data == g_pictures[0] || data == g_pictures[1]); }

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    gpu::TargetBase* target = context.FindTarget(state.rt, false);
    gpu::TextureDesc read;
    if (!target || count < 3 || !gpu::DescribeStage(state, 0, read)) return;
    gpu::TargetBase* source =
        context.FindTarget({.header = state.textures[0], .data = read.data, .format = read.format}, false);
    if (!source || source == target) return;
    gpu::Picture* picture = context.ReadTarget(*source);
    if (!picture) return;
    const bool across = values[0] != 0;
    const float scale = float(target->w) / float(target->gw);
    const float whole = float(across ? target->w : target->h);
    Constants c{.along = {across ? 1.0f : 0.0f, across ? 0.0f : 1.0f},
                .taps = float((count - 1) / 2),
                .point = state.tss[0][gpu::kTssMagFilter] < kLinear ? 1.0f : 0.0f};
    for (uint32_t i = 0; i * 2 + 2 < count; i++) {
        const float moved = values[1 + i * 2];
        const float inside = (std::abs(moved) - kHalfPixel) * scale;  // the edges that are the picture's reach it
        c.tap[i] = {moved * scale, values[2 + i * 2], moved > 0 ? inside : 0,
                    moved < 0 ? whole - inside - 2 * kHalfPixel * scale : whole};
    }
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "blur", .in = {picture}, .constants = &c, .bytes = sizeof(c)};
    // the first of the console's draws replaced what was there, the others were added: beside the first, what an
    // earlier pass left stays under them
    const int32_t from = int32_t(std::ceil(c.tap[0][2] - 0.5f)), to = int32_t(std::ceil(c.tap[0][3] - 0.5f));
    const auto draw = [&](int32_t first, int32_t last, gpu::PassBlend blend) {
        if (first >= last) return;
        pass.blend = blend;
        if (across)
            pass.rect[0] = first, pass.rect[2] = last, pass.rect[1] = 0, pass.rect[3] = int32_t(target->h);
        else
            pass.rect[1] = first, pass.rect[3] = last, pass.rect[0] = 0, pass.rect[2] = int32_t(target->w);
        context.RunPass(pass, *target);
    };
    draw(from, to, gpu::PassBlend::None);
    draw(0, from, gpu::PassBlend::Add);
    draw(to, int32_t(whole), gpu::PassBlend::Add);
}

}  // namespace glow_blur
