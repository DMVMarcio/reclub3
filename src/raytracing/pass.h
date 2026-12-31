#pragma once
#include <cstdint>
#include <memory>
#include <string>

#include "raytracing/world.h"

namespace rays {

// a full screen pixel shader that follows rays and writes one picture of four floats, of 16 or 32 bits, with no target bound.
// Constants at b1, pictures at t0 to t3, a linear sampler at s0 and a point one at s1, as the renderer's own passes have
// them; what RAY_HLSL declares; `extra`, a list of anything, at t3 of space1; and the picture it writes at u0
struct Pass {
    const std::string* hlsl;
    const char* ps;
    gpu::Picture* in[4] = {};
    gpu::Picture* out;
    const void* constants;
    size_t bytes;
    const void* extra = nullptr;
    size_t extra_bytes = 0;
    int32_t rect[4];  // left, top, right and bottom
};

class Passes {
public:
    Passes();
    ~Passes();
    void Start(Card& card);
    void Stop();  // before the card goes
    // through the world as last built, whose records those are; the card is open. False while its shaders are being
    // made, on a thread of their own, or when they failed
    bool Run(World& world, const Sent& records, const Pass& pass);

private:
    struct Parts;
    std::unique_ptr<Parts> parts_;
};

}  // namespace rays

// What a shader needs to follow rays through the world; places and directions are the world's.
#define RAY_HLSL \
    R"(
RaytracingAccelerationStructure world : register(t0, space1);
struct Record { uint vertices; uint triangles; uint image; uint flags; float bright; float hole; uint2 unused; };
StructuredBuffer<Record> records : register(t1, space1);
ByteAddressBuffer geometry : register(t2, space1);
Texture2D<float4> images[] : register(t0, space2);
SamplerState tiled : register(s2);
#ifdef __spirv__
[[vk::image_format("unknown")]]  // of 16 or 32 bits
#endif
RWTexture2D<float4> drawn : register(u0);

static const uint SEE_THROUGH = 1, REFLECTS = 2, NO_TEXTURE = 4;

struct Hit {
    float away;   // metres, below 0 when nothing is there
    uint record, triangle_;
    float2 across;
    float3 normal;  // towards where the ray came from
};
struct Surface { float4 colour; float3 normal; uint flags; };

uint3 Corners(Record r, uint t) { return r.vertices + geometry.Load3(r.triangles + t * 12) * 28; }

float4 Colour(uint word) { return float4(word & 255, word >> 8 & 255, word >> 16 & 255, word >> 24) / 255; }

float3 Direction(uint word) {
    int3 v = int3(word << 24, word << 16, word << 8) >> 24;
    return float3(v) / 127;
}

// texture times colour, as the console draws it
float4 Paint(Record r, uint t, float2 across, float level) {
    uint3 at = Corners(r, t);
    float3 part = float3(1 - across.x - across.y, across);
    float4 colour = Colour(geometry.Load(at.x + 24)) * part.x + Colour(geometry.Load(at.y + 24)) * part.y +
                    Colour(geometry.Load(at.z + 24)) * part.z;
    if (!(r.flags & NO_TEXTURE)) {
        float2 uv = asfloat(geometry.Load2(at.x + 16)) * part.x + asfloat(geometry.Load2(at.y + 16)) * part.y +
                    asfloat(geometry.Load2(at.z + 16)) * part.z;
        colour *= images[NonUniformResourceIndex(r.image)].SampleLevel(tiled, uv, level);
    }
    return float4(colour.rgb * r.bright, colour.a);
}

bool Solid(uint record, uint t, float2 across) {
    Record r = records[record];
    return Paint(r, t, across, 0).a > r.hole;
}

#define FOLLOW(query) \
    while (query.Proceed()) { \
        if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && \
            Solid(query.CandidateInstanceID(), query.CandidatePrimitiveIndex(), query.CandidateTriangleBarycentrics())) \
            query.CommitNonOpaqueTriangleHit(); \
    }

RayDesc Ray(float3 from, float3 along, float nearest, float farthest) {
    RayDesc ray;
    ray.Origin = from;
    ray.Direction = along;
    ray.TMin = nearest;
    ray.TMax = farthest;
    return ray;
}

// whether anything stands in the way
bool Blocked(float3 from, float3 along, float farthest) {
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> query;
    query.TraceRayInline(world, RAY_FLAG_NONE, 0xFF, Ray(from, along, 0, farthest));
    FOLLOW(query)
    return query.CommittedStatus() != COMMITTED_NOTHING;
}

// the first thing in the way
Hit Follow(float3 from, float3 along, float nearest, float farthest) {
    RayQuery<RAY_FLAG_NONE> query;
    query.TraceRayInline(world, RAY_FLAG_NONE, 0xFF, Ray(from, along, nearest, farthest));
    FOLLOW(query)
    Hit hit = (Hit)0;
    hit.away = -1;
    if (query.CommittedStatus() == COMMITTED_NOTHING) return hit;
    hit.away = query.CommittedRayT();
    hit.record = query.CommittedInstanceID();
    hit.triangle_ = query.CommittedPrimitiveIndex();
    hit.across = query.CommittedTriangleBarycentrics();
    Record r = records[hit.record];
    uint3 at = Corners(r, hit.triangle_);
    float3 part = float3(1 - hit.across.x - hit.across.y, hit.across);
    float3 a = asfloat(geometry.Load3(at.x)), b = asfloat(geometry.Load3(at.y)), c = asfloat(geometry.Load3(at.z));
    float3 flat = cross(b - a, c - a);
    // the smooth one where the shape has them
    float3 n = Direction(geometry.Load(at.x + 12)) * part.x + Direction(geometry.Load(at.y + 12)) * part.y +
               Direction(geometry.Load(at.z + 12)) * part.z;
    if (dot(n, n) < 0.1) n = flat;
    n = normalize(mul((float3x3)query.CommittedObjectToWorld3x4(), n));
    hit.normal = dot(n, along) > 0 ? -n : n;
    return hit;
}
)"
