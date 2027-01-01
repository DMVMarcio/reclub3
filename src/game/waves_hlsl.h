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
// Waves of many lengths, each at the speed water gives it, with crests narrower than troughs. The long ones are
// rows, and the short, which ride on them, hills without a pattern, as rows of those would draw lines. `sea`: 1 for the
// open sea, 0 for a canal; `pixel`: metres one covers
//
// San Diego's sea rises from some 350 m on to over 20 m, like a wall, for no end of it to show. OnSea tells the place on a
// flat one that a look from `from` to `world` has instead, farther and farther up to the top of that, and in `pixel` the
// metres one covers there; `one` is what it covers a metre ahead
float2 OnSea(float3 from, float3 world, float one, float sea, out float pixel) {
    static const float LEVEL = -3;
    float3 way = world - from;
    float along = length(way), down = -way.y / along, reach = along;
    [flatten] if (sea == 1 && from.y > LEVEL + 0.5) {
        down = 0.5 * (down + sqrt(down * down + 0.0001));
        reach = (from.y - LEVEL) / down;
    }
    pixel = reach * one / sqrt(max(down, 0.005));
    return from.xz + way.xz / along * reach;
}
// hills and dales with no pattern, one to a unit: how high, about -0.6 to 0.6, and how that changes along each way
float2 Lean(int2 cell) {
    uint h = uint(cell.x) * 0x9E3779B1u ^ uint(cell.y) * 0x85EBCA77u;
    h = (h ^ (h >> 15)) * 0x2C1B3C6Du;
    h ^= h >> 13;
    return float2(h & 0xFFFF, h >> 16) / 32767.5 - 1;
}
float3 Hills(float2 at) {
    float2 cell = floor(at), f = at - cell;
    int2 c = int2(cell);
    float2 u = f * f * f * (f * (f * 6 - 15) + 10), du = 30 * f * f * (f * (f - 2) + 1);
    float2 ga = Lean(c), gb = Lean(c + int2(1, 0)), gc = Lean(c + int2(0, 1)), gd = Lean(c + int2(1, 1));
    float va = dot(ga, f), vb = dot(gb, f - float2(1, 0)), vc = dot(gc, f - float2(0, 1)), vd = dot(gd, f - 1);
    return float3(va + u.x * (vb - va) + u.y * (vc - va) + u.x * u.y * (va - vb - vc + vd),
                  ga + u.x * (gb - ga) + u.y * (gc - ga) + u.x * u.y * (ga - gb - gc + gd) +
                      du * (u.yx * (va - vb - vc + vd) + float2(vb, vc) - va));
}
Waves WavesAt(float2 at, float seconds, float pixel, float sea) {
    Waves w = (Waves)0;
    float size = lerp(3.2, 22, sea), steep = lerp(0.050, 0.072, sea), most = 0;
    // wind comes in gusts, and leaves some of it smooth
    float gust = 0.72 + 0.28 * sin(at.x * 0.061 + 2.1 * sin(at.y * 0.043 + seconds * 0.05) + seconds * 0.07);
    // no crest is straight
    float3 bend = Hills(at / (size * 1.9) + seconds * 0.02);
    at += size * 0.14 * bend.yz;
    for (int i = 0; i < 12; i++) {
        bool swell = i < (sea > 0.5 ? 4 : 2);
        float2 way;
        // the long ones go with the wind, and the shorter the more any way
        sincos(0.9 + (frac(i * 0.618 + 0.3) - 0.5) * min(lerp(3.5, 1.6, sea) + i * 0.45, 6.2), way.y, way.x);
        float2 side = float2(-way.y, way.x);
        float k = 6.2832 / size, left = saturate(size / (3 * pixel) - 0.4), much = steep * (swell ? 1 : gust), crest = 0;
        float2 leans = 0;
        [branch] if (left <= 0) {
            // too small to be seen here, and so are the rest
        } else if (swell) {
            // they come in groups, and a crest ends somewhere
            float group = 0.55 + 0.45 * sin(bend.x * 7 + i * 2.1 + dot(side, at) * k * 0.13);
            float phase = dot(way, at) * k + seconds * sqrt(9.8 * k) + i * 2.3;
            crest = exp(sin(phase) - 1) * group;
            leans = way * crest * cos(phase) * 1.7;
        } else {
            // The same few waves over and over would draw lines: the short ones are hills that the wind drives, longer
            // across it, each size its own way
            float2 cell = size * float2(0.5, 1.15);
            float3 hill = Hills(float2(dot(way, at) + seconds * sqrt(9.8 / k), dot(side, at)) / cell + i * 17.7);
            float high = max(0.5 + 0.9 * hill.x, 0);
            crest = 1.5 * high * high;
            leans = (way * hill.y + side * hill.z * (cell.x / cell.y)) * high * 1.2;
        }
        [flatten] if (left > 0) {
            w.slope += leans * much * left;
            w.height += crest * size * left;
            at += leans * (swell ? 0.16 : 0.05) / k;
        }
        most += size;
        w.lost += 0.35 * much * much * (1 - left);
        size *= swell ? 0.72 : 0.66;
    }
    w.height /= most;
    return w;
}
)"

// How open water mirrors: OpenMirror tells how much of what comes from above it sends back, by how straight it is looked
// at, a little more than real water, for a dark city to be seen in it. FarLook tells what the picture shows along a ray
// that leaves `at`, a place the camera sees: the shore, however far, or the sky, `metres` away, below 0 for the sky. After VIEW_HLSL,
// SKY_OVER_HLSL, `scene`, a copy of the picture, and IsWater, which tells where such water is
#define OPEN_WATER_HLSL                                                                                                \
    R"(
float OpenMirror(float straight) { return 0.07 + 0.93 * pow(1 - straight, 4); }

// nothing but the sky there: the end of the view is not as far in every place
bool Empty(float2 at) { return depth.Load(int3(clamp(at, first, last), 0)).r <= 0.02 * (depth_scale - 1); }

// far waves send back a stretch of the sky, not one place of it. What is not in the picture is made up
float3 SkyLook(float3 colour, float3 ray, float3 up) {
    float4 sum = 0;
    float2 edge = 0.02 * (last - first);
    [loop] for (int i = 0; i < 5; i++) {
        float3 way = ray + up * (0.025 * i * i * 0.5);
        float3 plain = SkyOver(colour, dot(normalize(way), up));
        float2 there = Pixel(way * 1e4), inside = clamp(there, first + edge, last - edge);
        float2 out_by = abs(there - inside) / (last - first);
        bool seen = way.z < -0.05 && Empty(inside) && Empty(inside + float2(0, 3));
        // one that looks at the sea's own end, or a house, goes by those over it
        if (!seen && i < 4 && way.z < -0.05 && all(out_by <= 0)) continue;
        float much = i < 4 ? 1 : 0.5;
        // a star would draw a line over all the sea
        float3 shown = min(scene.Load(int3(inside, 0)).rgb, scene.Load(int3(inside + float2(4, 0), 0)).rgb);
        sum += float4(seen ? lerp(shown, plain, saturate(max(out_by.x, out_by.y) * 1.5)) : plain, 1) * much;
    }
    return sum.rgb / sum.a;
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
        // the sea is not to be seen in itself, where it rises or is made of sheets of two heights. Its smoothed edge
        // is not known for water
        if (!Empty(pixel + by * t) && 1 / lerp(near, far, t) > there && !IsWater(pixel + by * t) &&
            !IsWater(pixel + by * t + float2(0, 2))) {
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
