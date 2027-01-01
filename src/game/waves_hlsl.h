#pragma once

// The surface of our own water at a place of the city, x and z in metres: water.cpp paints it, and materials.cpp tells
// the reflections which way it leans.
#define WAVES_HLSL                                                                                                     \
    R"(
struct Waves {
    float2 slope;  // metres up for each along x and z
    float height;  // 0 in a trough to about 1 on a crest
    float lost;    // the slopes of those too small for a pixel, squared: how rough it is instead
};
// Waves of many lengths, each at the speed water gives it, with crests narrower than troughs. The short ones ride on
// the long. `sea`: 1 for the open sea, 0 for a canal; `pixel`: metres one covers
Waves WavesAt(float2 at, float seconds, float pixel, float sea) {
    Waves w = (Waves)0;
    float size = lerp(3.2, 22, sea), steep = lerp(0.050, 0.072, sea), most = 0;
    // wind comes in gusts, and leaves some of it smooth
    float gust = 0.72 + 0.28 * sin(at.x * 0.061 + 2.1 * sin(at.y * 0.043 + seconds * 0.05) + seconds * 0.07);
    for (int i = 0; i < 14; i++) {
        float2 way;
        // the long ones go with the wind, and the shorter the more any way
        sincos(0.9 + (frac(i * 0.618 + 0.3) - 0.5) * min(lerp(3.5, 1.6, sea) + i * 0.45, 6.2), way.y, way.x);
        float k = 6.2832 / size, phase = dot(way, at) * k + seconds * sqrt(9.8 * k) + i * 2.3;
        float crest = exp(sin(phase) - 1), leans = crest * cos(phase);
        // they come in groups, and a crest ends somewhere
        float group = 0.55 + 0.45 * sin(dot(float2(way.y, -way.x), at) * k * 0.31 + i * 1.7) *
                                 sin(dot(way, at) * k * 0.17 - seconds * 0.4 + i * 2.9);
        float left = saturate(size / (3 * pixel) - 0.4) * group, much = steep * (i < 4 ? 1 : gust);
        w.slope += way * leans * 1.7 * much * left;
        w.height += crest * size * left;
        most += size;
        w.lost += 0.35 * much * much * (1 - left / group);
        // no crest is straight: else short ones make a net
        at += way * leans * 0.28 / k + 0.10 * size * sin(at.yx * 1.7 / size + float2(i * 1.9, i * 2.7 + seconds * 0.3));
        size *= 0.72;
    }
    w.height /= most;
    return w;
}
)"

// How open water mirrors: OpenMirror tells how much of what comes from above it sends back, by how straight it is looked
// at, a little more than real water, for a dark city to be seen in it. FarLook tells what the picture shows along a ray
// that leaves `at`, a place the camera sees: the shore, however far, or the sky, `metres` away, below 0 for the sky. After VIEW_HLSL, SKY_OVER_HLSL and
// `scene`, a copy of the picture
#define OPEN_WATER_HLSL                                                                                                \
    R"(
float OpenMirror(float straight) { return 0.07 + 0.93 * pow(1 - straight, 4); }

float3 SkyLook(float3 colour, float3 ray, float3 up) {
    float3 plain = SkyOver(colour, dot(ray, up));
    float2 there = Pixel(ray * 1e4), inside = clamp(there, first, last);
    if (ray.z > -0.05 || Ahead(inside) < 3000) return plain;
    float2 out_by = abs(there - inside) / (last - first);
    return lerp(scene.Load(int3(inside, 0)).rgb, plain, saturate(max(out_by.x, out_by.y) * 1.5));
}

float3 FarLook(float2 pixel, float3 at, float3 ray, float3 up, float3 colour, out float metres) {
    static const float FARTHEST = 1200;
    static const int WALK = 28;
    float reach = ray.z > 0 ? min(FARTHEST, (-at.z - 0.5) / ray.z) : FARTHEST;
    float3 end = at + ray * reach;
    float2 by = Pixel(end) - pixel;
    by = abs(by) < 1e-3 ? 1e-3 : by;
    float2 room = (by > 0 ? last - pixel : first - pixel) / by;
    float whole = saturate(min(room.x, room.y)), near = 1 / -at.z, far = 1 / -end.z, before = 0;
    float begin = Turn(pixel);
    metres = -200;
    [loop] for (int i = 0; i < WALK; i++) {
        float t = whole * (i + 0.2 + 0.8 * begin) / WALK, there = Ahead(pixel + by * t);
        if (there < 3000 && 1 / lerp(near, far, t) > there) {
            float low = before, high = t;
            [loop] for (int j = 0; j < 5; j++) {
                float mid = (low + high) / 2;
                if (1 / lerp(near, far, mid) > Ahead(pixel + by * mid)) high = mid; else low = mid;
            }
            float2 hit = pixel + by * high;
            float distance = 1 / lerp(near, far, high);
            float3 to = Place(hit) - at;
            if (distance - Ahead(hit) < 0.6 + 0.06 * distance && dot(to, up) > 0.02) {
                float2 margin = min(hit - first, last - hit) / (0.06 * (last - first));
                metres = length(to);
                return lerp(SkyLook(colour, ray, up), scene.Load(int3(hit, 0)).rgb, saturate(min(margin.x, margin.y)));
            }
        }
        before = t;
    }
    return SkyLook(colour, ray, up);
}
)"
