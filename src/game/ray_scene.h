#pragma once
#include <cstdint>
#include <string>

#include "game/scene.h"
#include "game/view.h"
#include "gpu/render_hooks.h"
#include "gpu/vertex.h"
#include "raytracing/pass.h"

// The city, its cars and everything solid in it, taken as the game draws it, for rays to be followed through.
namespace ray_scene {

// game thread
void SendBegin(const scene::Camera& camera);  // a view's picture is cleared and nothing is drawn in it

// render thread
void Begin(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);
void Draw(const gpu::State& state, const gpu::Assembled& geometry);  // before each draw
void Drawn(gpu::RenderContext& context, const gpu::State& state);    // and after it
// what comes between is a block to be kept while it is near, and not drawn where anyone sees it: of scene::kRayBlock
void Learn(const float* values, uint32_t count);
bool Learning();
void End();                               // nothing more of the view is wanted
void Reset(gpu::RenderContext& context);  // a renderer started, or dropped its pictures
void Stop();                              // it is about to go

// the first constants of a pass that follows rays
struct Eye {
    view::View view;
    float right[3], unused0, up[3], unused1, back[3], unused2, place[3], unused3;
};
// of the view being drawn, its pixels not fitted to any target yet; null when there is none
const Eye* View();

struct Pass {
    const std::string* hlsl;  // begins with RAY_VIEW_HLSL
    const char* ps;
    gpu::Picture* in[4];
    gpu::Picture* out;  // R16G16B16A16_FLOAT
    const void* constants;
    size_t bytes;
    const int32_t* rect;
    const void* extra = nullptr;
    size_t extra_bytes = 0;
};
// through all that is drawn by now; false when it could not, or its shaders are still being made
bool Run(gpu::RenderContext& context, const Pass& pass);

}  // namespace ray_scene

// `more` declares the pass's own constants. World() turns a direction the camera sees into the world's, Seen() back
#define RAY_VIEW_HLSL(more)                                                                   \
    RAY_HLSL VIEW_HLSL(                                                                       \
        "float3 eye_right; float un0; float3 eye_up; float un1; float3 eye_back; float un2; " \
        "float3 eye_place; float un3;" more)                                                  \
        R"(
float3 World(float3 v) { return eye_right * v.x + eye_up * v.y + eye_back * v.z; }
float3 Seen(float3 v) { return float3(dot(v, eye_right), dot(v, eye_up), dot(v, eye_back)); }
// off the surface, by as much as the depth may be wrong there
float3 Above(float3 at, float3 normal) { return eye_place + World(at + normal * (0.015 + 0.002 * -at.z)); }
)"
