#pragma once
#include <vector>

#include "game/scene.h"
#include "gpu/render_hooks.h"

// How thick the smoke, dust, spray and steam around the camera are, in cells of the air, for lights to find what stands
// in their way.
namespace smoke_shade {

struct Ball {
    float place[3], radius;  // metres, in the world
    float thick;             // of its middle: what a ray right through it loses, as a power of e
};

// what a pass needs to read it, as SMOKE_MAP declares it
struct Map {
    float base[3], on;  // the corner of the cells, in the world; 0 when there is no smoke
    float low[3], unused0;
    float high[3], unused1;
};

// game thread
bool Wanted();
void Send(const scene::Camera& camera, std::vector<Ball>& balls);  // those of this frame

// render thread
void Make(gpu::RenderContext& context, const float* values, uint32_t count);
gpu::Picture* Find(gpu::RenderContext& context, Map& map);  // the last made; null when nothing is in the air
void Reset();

}  // namespace smoke_shade

#define SMOKE_MAP \
    "float3 smoke_base; float smoke_on; float3 smoke_low; float smoke_un0; float3 smoke_high; float smoke_un1;"
// `smoke` is a Texture2D<float4> with those cells. Places are the world's
#define SMOKE_HLSL \
    R"(
static const float SMOKE_CELL = 0.75;  // metres
static const int SMOKE_WIDE = 128, SMOKE_HIGH = 16, SMOKE_TILES = 4;

float SmokeCell(int3 at) {
    if (any(at < 0) || at.x >= SMOKE_WIDE || at.z >= SMOKE_WIDE || at.y >= SMOKE_HIGH) return 0;
    return smoke.Load(int3(int2(at.y % SMOKE_TILES, at.y / SMOKE_TILES) * SMOKE_WIDE + at.xz, 0)).r;
}
// what a metre of the air there takes, as a power of e
float SmokeAt(float3 place) {
    float3 cell = (place - smoke_base) / SMOKE_CELL - 0.5, part = frac(cell);
    int3 at = int3(floor(cell));
    float sum = 0;
    [unroll] for (int i = 0; i < 8; i++) {
        int3 to = int3(i & 1, i >> 1 & 1, i >> 2);
        float3 share = lerp(1 - part, part, float3(to));
        sum += SmokeCell(at + to) * share.x * share.y * share.z;
    }
    return sum;
}
// how much light comes through from a place `far` metres along the way; turn, 0 to 1, moves the steps
float PastSmoke(float3 from, float3 way, float far, float turn) {
    if (smoke_on <= 0) return 1;
    // only between the lowest and the highest, the first and the last there is
    float3 slow = abs(way) < 1e-4 ? 1e-4 : way;
    float3 a = (smoke_low - from) / slow, b = (smoke_high - from) / slow;
    float3 near3 = min(a, b), far3 = max(a, b);
    float begin = max(max(near3.x, near3.y), max(near3.z, 0)), end = min(min(far3.x, far3.y), min(far3.z, far));
    if (end <= begin) return 1;
    const int STEPS_ = 8;
    float each = (end - begin) / STEPS_, sum = 0;
    for (int i = 0; i < STEPS_; i++) sum += SmokeAt(from + way * (begin + (i + turn) * each));
    return exp(-sum * each);
}
)"
