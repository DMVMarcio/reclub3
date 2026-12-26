#pragma once

// After RAY_VIEW_HLSL and a `Texture2D<float4> scene`, a copy of the picture: what a ray sees where it hits, which is
// the picture itself where it shows the place, or else the shape's own paint.
#define RAY_LOOK_HLSL \
    R"(
float3 Look(Hit hit, float3 from, float3 along) {
    Record r = records[hit.record];
    float3 paint = Paint(r, hit.triangle_, hit.across, clamp(log2(hit.away / 12), 0, 4)).rgb;
    float3 there = Seen(from + along * hit.away - eye_place);
    if (there.z > -0.5) return paint;
    float2 at = Pixel(there);
    float2 margin = min(at - first, last - at) / (0.04 * (last - first));
    float shown = saturate(min(margin.x, margin.y));
    if (shown <= 0 || abs(Ahead(at) + there.z) > 0.15 + 0.01 * -there.z) return paint;
    return lerp(paint, scene.Load(int3(at, 0)).rgb, shown);
}
)"
