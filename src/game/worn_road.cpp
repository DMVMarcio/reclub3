// The console's streets repeat one picture of 128 pixels every ten metres. Its own pixels are changed as they are drawn,
// before the game lights them, so that all that follows (relief, lamps, reflections) goes by the worn street.
//
// Those pictures run along the street, with a lane in so much of their height: that tells where wheels roll, where oil
// drips and which way a patch lies. What is added has its place in the world, or it would repeat as the picture does.
#include "game/worn_road.h"

#include <algorithm>
#include <array>
#include <map>
#include <string_view>
#include <utility>

#include "common/effects.h"
#include "game/potholes_hlsl.h"
#include "game/real_depth.h"
#include "game/sun_moon.h"
#include "game/weather.h"
#include "gpu/shaders.h"
#include "gpu/texture.h"
#include "kernel/kernel.h"

namespace {

constexpr size_t kMark = 0;       // the first of five registers of the vertex programs, which these draws have none of
constexpr size_t kView = 2;       // D3DTS_VIEW
constexpr float kMarked = -4097;  // window_rooms.cpp has -4096

const char* const kHlsl = R"(
static const float3 LUMA = float3(0.299, 0.587, 0.114);

float Random(int2 cell) {
    uint n = uint(cell.x) * 1597334677u ^ uint(cell.y) * 3812015801u;
    n = (n ^ (n >> 15)) * 2246822519u;
    return float((n ^ (n >> 13)) & 0xFFFFFF) / 16777215;
}
float Noise(float2 p) {
    p = float2(0.80 * p.x - 0.60 * p.y, 0.60 * p.x + 0.80 * p.y);  // off the axes, which most streets follow
    float2 cell = floor(p), f = p - cell;
    f = f * f * (3 - 2 * f);
    int2 at = int2(cell);
    return lerp(lerp(Random(at), Random(at + int2(1, 0)), f.x), lerp(Random(at + int2(0, 1)), Random(at + 1), f.x), f.y);
}
// how much of what is `size` metres wide is left where a pixel covers `pixel`
float Left(float size, float pixel) { return saturate(1.5 - 1.2 * pixel / size); }

struct Street {
    float2 at;             // the place in the world, x and z in metres
    float2 along, across;  // the way the street runs there, and to its side
    float lane;            // metres from the middle of the lane, along `across`
    float wide;            // of the lane, 0 where there is none
    float pixel;           // metres one covers, the longer way
};

// A few things lie about, one at most in each cell of `size` metres. How far the place is from the one'th of the four
// that can reach it, along and across the street, in the middle of a lane where there are lanes
float2 From(Street s, float size, int one, int seed, out int2 cell) {
    cell = int2(floor(s.at / size - 0.5)) + int2(one & 1, one >> 1);
    float2 there = (cell + 0.5 + 0.5 * (float2(Random(cell + seed), Random(cell - seed)) - 0.5)) * size;
    float2 away = float2(dot(s.at - there, s.along), dot(s.at - there, s.across));
    if (s.wide > 0) {
        float lane = s.lane - away.y;
        away.y += lane - round(lane / s.wide) * s.wide;
    }
    return away;
}

// how far within a box, metres
float Within(float2 p, float2 half_size) { return min(half_size.x - abs(p.x), half_size.y - abs(p.y)); }
float Edge(float far, float pixel) { return saturate(far / max(pixel, 0.004) + 0.5); }

// Where a noise with cells of `size` metres crosses its middle runs a line without an end, as wide as asked: how far it
// is comes from how steep the noise is there
float Line(float2 at, float size, float wide, float pixel) {
    float2 p = at / size, cell = floor(p), f = p - cell, t = f * f * (3 - 2 * f), by = 6 * f * (1 - f);
    int2 c = int2(cell);
    float n = Random(c), e = Random(c + int2(1, 0)), s = Random(c + int2(0, 1)), b = Random(c + 1);
    float value = lerp(lerp(n, e, t.x), lerp(s, b, t.x), t.y);
    float2 steep = by * float2(lerp(e - n, b - s, t.y), lerp(s - n, b - e, t.x));
    float far = abs(value - 0.5) / max(length(steep), 0.05) * size;
    return saturate((0.5 * wide - far) / max(pixel, 0.004) + 0.5) * saturate(wide / pixel);
}

// the middle distance between the two nearest points of a scatter, 0 where stones meet
float Stones(float2 p) {
    int2 cell = int2(floor(p));
    float first = 9, second = 9;
    for (int y = -1; y <= 1; y++) {
        for (int x = -1; x <= 1; x++) {
            int2 at = cell + int2(x, y);
            float far = length(at + 0.15 + 0.7 * float2(Random(at + 91), Random(at - 57)) - p);
            second = min(second, max(far, first));
            first = min(first, far);
        }
    }
    return second - first;
}

)" POTHOLES_HLSL R"(
// What the street is made of. Its picture's smaller levels stop before all of it is one pixel, so it is asked for in a few
// places away from the markings; where those can be anywhere, the darker ones tell
float3 Bare(float2 uv, bool sides, bool lanes, bool painted) {
    if (sides) return tex0.SampleLevel(smp0, float2(uv.x, 0.9), 2).rgb;
    float3 sum = 0, least = 1;
    for (int i = 0; i < 8; i++) {
        float v = lanes ? c[0].y + c[0].z * (i & 1 ? 0.36 : 0.64) : i * 0.125 + 0.06;
        float3 one = tex0.SampleLevel(smp0, float2(i * 0.125, v), 5).rgb;
        sum += one / 8;
        if (dot(one, LUMA) < dot(least, LUMA)) least = one;
    }
    return painted ? lerp(least, sum, 0.25) : sum;
}

// Where the asphalt has broken out: a look goes on down until it meets the bottom or a side. What lies there and how much
// of the street's own colour is left
float4 Broken(Street s, Hole hole, float3 ray, float3 bare) {
    static const int STEPS = 12;
    float2 slides = ray.xz / max(-ray.y, 0.12);  // along the street for each metre down
    float water = HoleWater(hole, c[4].y), at = 0, last = 0, here = HoleDepth(hole, s.at), before = here;
    float out_of_it = saturate((HoleFar(hole, s.at) - 0.97) / 0.06);
    if (here <= 0) return float4(bare, out_of_it);
    float end = min(hole.deep, water);
    [loop] for (int i = 1; i <= STEPS && here > at; i++) {
        last = at;
        before = here;
        at = end * i / STEPS;
        here = HoleDepth(hole, s.at + slides * at);
    }
    bool wet = here > at && water < hole.deep;
    if (here <= at) at = lerp(last, at, saturate((before - last) / max(before - last + at - here, 1e-5)));
    float2 found = s.at + slides * at;
    float bottom = at / hole.deep;
    float stones = Noise(found / 0.035) * Left(0.035, s.pixel) + 0.5 * (1 - Left(0.035, s.pixel));
    float lumps = Noise(found / 0.10 + 3) * Left(0.10, s.pixel) + 0.5 * (1 - Left(0.10, s.pixel));
    // the bed is gravel, paler than the layers of tar at its sides
    float3 bed = lerp(bare * 0.6, bare * float3(1.0, 0.95, 0.88), smoothstep(0.6, 0.95, bottom));
    bed *= 0.45 + 0.7 * stones + 0.4 * lumps;
    // sides that face the light are bright, the others dark
    float by = max(0.02, s.pixel);
    float2 falls = float2(HoleDepth(hole, found + float2(by, 0)), HoleDepth(hole, found + float2(0, by))) -
                   HoleDepth(hole, found);
    falls += float2(Noise((found + float2(by, 0)) / 0.10 + 3), Noise((found + float2(0, by)) / 0.10 + 3)) * 0.02 - lumps * 0.02;
    float3 normal = normalize(float3(falls.x, by, falls.y));
    bed *= 0.3 + 0.75 * saturate(dot(normal, normalize(float3(c[4].z, 1.2, c[4].w))));
    float dark = 0;
    [unroll] for (int k = 1; k <= 3; k++) {
        float up = at * (1 - k / 3.5);
        dark = max(dark, saturate((up - HoleDepth(hole, found + c[4].zw * (at - up))) / 0.012));
    }
    bed *= (1 - 0.6 * dark) * lerp(1, 0.75, bottom);
    if (wet) bed = bare * 0.3;  // the sky and the lamps in it are of wet_road.cpp
    return float4(bed, out_of_it);
}

float4 Worn(float2 uv, float3 seen) {
    float2 du = ddx(uv), dv = ddy(uv);
    float4 kept = tex0.Sample(smp0, uv);
    float3 from = seen - float3(c[1].w, c[2].w, c[3].w);
    float3 world = float3(dot(c[1].xyz, from), dot(c[2].xyz, from), dot(c[3].xyz, from));
    float3 right = ddx(world), down = ddy(world), faces = cross(right, down);
    float area = max(dot(faces, faces), 1e-20);
    if (abs(faces.y) < 0.8 * sqrt(area)) return kept;

    float3 by_right = cross(down, faces) / area, by_down = cross(faces, right) / area;
    float2 u = (by_right * du.x + by_down * dv.x).xz, v = (by_right * du.y + by_down * dv.y).xz;
    Street s;
    s.at = world.xz;
    s.along = normalize(u + 1e-9);
    s.across = float2(-s.along.y, s.along.x);
    if (dot(s.across, v) < 0) s.across = -s.across;
    s.pixel = max(length(right), length(down));
    float metres = 1 / max(length(v), 1e-3);  // the picture's height
    float place = (frac(uv.y) - c[0].y) / max(c[0].z, 1e-3);
    bool sides = c[0].w > 1, lanes = !sides && c[0].z > 0 && place >= 0;
    s.wide = lanes ? c[0].z * metres : 0;
    s.lane = (frac(place) - 0.5) * s.wide;
    bool painted = c[0].w > 0;
    if (sides ? place >= 0 && place < 1 : c[0].z > 0 && place < 0) return kept;  // the kerb
    float left = saturate((160 - length(seen)) / 60);
    if (left <= 0) return kept;

    // The picture's own cracks and patches come back at every turn of it: it slides along the street by a step that
    // changes from place to place, but for the markings between the lanes
    float3 base = kept.rgb;
    float slides = painted ? 0 : lanes ? saturate((0.5 * s.wide - abs(s.lane) - 0.45) / 0.3) : 1;
    [branch] if (slides > 0) {
        float step_at = Noise(s.at / 9.0 + 71) * 9;
        int one = int(floor(step_at));
        float2 way = float2(1, lanes ? 0 : 0.618);
        float3 a = tex0.SampleGrad(smp0, uv + way * Random(int2(one, 5)), du, dv).rgb;
        float3 b = tex0.SampleGrad(smp0, uv + way * Random(int2(one + 1, 5)), du, dv).rgb;
        base = lerp(base, lerp(a, b, smoothstep(0.3, 0.7, frac(step_at))), slides);
    }

    float3 bare = Bare(uv, sides, lanes, painted);
    float level = dot(bare, LUMA), wheels = lanes ? exp(-pow((abs(s.lane) - 0.78) / 0.3, 2)) : 0;
    float large = Noise(s.at / 14.0 + 3), middle = Noise(s.at / 3.4 + 19), small = Noise(s.at / 0.42 + 40);
    float grit = Noise(s.at / 0.05) * Left(0.05, s.pixel) + 0.5 * (1 - Left(0.05, s.pixel));

    // markings go in flakes, sooner in some stretches than in others and under the wheels
    float chips = (Noise(s.at / 0.17) + Noise(s.at / 0.09 + 7) + small) / 3;
    float flakes = 0.3 * Noise(s.at / 11.0 + 200) + 0.24 * middle + 0.46 * lerp(0.5, lerp(chips, grit, 0.3), Left(0.2, s.pixel));
    float gone = 0.85 * smoothstep(0.43, 0.58, flakes + 0.05 * wheels) * left;
    float yellow = base.r - base.b - bare.r + bare.b;
    float paint = smoothstep(0.07, 0.2, dot(base, LUMA) - level + 0.6 * max(yellow, 0));
    base = lerp(base, bare * (0.86 + 0.28 * grit), paint * gone);

    float much = 1;
    // rolled dark where wheels go and oil drips between them, pale with dust where neither does
    if (lanes) {
        float drips = exp(-pow(s.lane / 0.34, 2)) * (0.5 + middle);
        much -= 0.07 * wheels + 0.10 * drips;
        much += 0.10 * saturate((abs(s.lane) - 0.5 * s.wide + 0.75) / 0.6) * (0.4 + large);
    }

    // patches: a square of younger asphalt, with a seam of tar around it
    [loop] for (int i = sides ? 4 : 0; i < 4; i++) {
        int2 cell;
        float2 p = From(s, 15, i, 7, cell);
        float has = Random(cell + 201);
        if (has > 0.42) continue;
        float2 half_size = float2(0.5 + 2.9 * pow(Random(cell + 33), 2), 0.45 + 0.75 * Random(cell + 77));
        if (has < 0.09) half_size = float2(5.5, 0.28);  // a trench for pipes
        p += (float2(Noise(s.at / 0.6), Noise(s.at / 0.6 + 50)) - 0.5) * 0.07;
        float within = Within(p, half_size);
        if (within < -0.1) continue;
        float in_it = Edge(within, s.pixel) * left, tone = 0.66 + 0.42 * Random(cell + 5);
        base = lerp(base, bare * tone * (0.82 + 0.36 * grit) * (0.92 + 0.16 * middle), 0.85 * in_it);
        float seam = Edge(0.032 - abs(within), s.pixel) * saturate(0.064 / s.pixel) * saturate(4 * small - 0.7);
        much *= 1 - 0.5 * seam * left;
    }

    // cracks, some of them filled with tar, which is wider and darker
    float2 bent = s.at + 1.1 * float2(Noise(s.at / 1.3), Noise(s.at / 1.3 + 9)) + 0.34 * float2(small, Noise(s.at / 0.38)) +
                  0.05 * float2(Noise(s.at / 0.07), Noise(s.at / 0.07 + 31));
    float worn = smoothstep(0.34, 0.56, 0.55 * large + 0.45 * middle);
    float crack = Line(bent, 4.3, 0.022 * (0.4 + small), s.pixel) * worn;
    crack = max(crack, 0.8 * Line(bent + 40, 1.7, 0.014, s.pixel) * smoothstep(0.55, 0.75, large));
    much *= 1 - 0.55 * crack * left;
    float tar = Line(bent + 900, 6.1, 0.075 * (0.5 + small), s.pixel);
    much *= 1 - 0.42 * tar * smoothstep(0.55, 0.65, Noise(s.at / 19.0 + 8)) * left;
    // where the ground gives way under the wheels it breaks into stones
    float breaks = smoothstep(0.66, 0.80, 0.6 * middle + 0.4 * large + 0.10 * wheels) * Left(0.12, s.pixel);
    [branch] if (breaks > 0) {
        float joint = Stones(s.at / 0.19 + 0.35 * float2(small, grit));
        much *= 1 - 0.5 * breaks * (1 - smoothstep(0.03, 0.10 + s.pixel / 0.19, joint));
    }

    Hole hole = (Hole)0;
    float open = 1;
    float3 inside = 0;
    [branch] if (c[4].x > 0 && s.pixel < 0.12) hole = FindHole(s.at);
    [branch] if (hole.size > 0) {
        hole.deep *= c[4].x;
        float3 ray = normalize(float3(dot(c[1].xyz, seen), dot(c[2].xyz, seen), dot(c[3].xyz, seen)));
        float4 there = Broken(s, hole, ray, bare);
        inside = there.rgb;
        open = lerp(1, there.a, left * saturate((0.12 - s.pixel) / 0.04));
        // it goes on breaking around it
        float rim = smoothstep(1.45, 1.0, HoleFar(hole, s.at));
        float joint = Stones(s.at / 0.13 + 0.35 * float2(small, grit));
        much *= 1 - 0.5 * rim * Left(0.1, s.pixel) * (1 - smoothstep(0.04, 0.14 + s.pixel / 0.13, joint));
        much *= 1 - 0.12 * rim;
    }

    // oil
    [loop] for (int j = sides ? 4 : 0; j < 4; j++) {
        int2 cell;
        float2 p = From(s, 6.5, j, 13, cell);
        if (Random(cell + 311) > 0.4) continue;
        float size = 0.12 + 0.5 * pow(Random(cell + 17), 3);
        float far = length(p / float2(1.5, 1)) / size + 0.9 * (small - 0.5) + 0.5 * (grit - 0.5);
        much *= 1 - (0.2 + 0.3 * Random(cell + 9)) * smoothstep(1.1, 0.5, far) * left;
    }

    // a pair of tyres that slid
    [loop] for (int k = sides ? 4 : 0; k < 4; k++) {
        int2 cell;
        float2 p = From(s, 30, k, 29, cell);
        if (Random(cell + 411) > 0.5) continue;
        float half_long = 2.5 + 6 * Random(cell + 3), turns = Random(cell + 21) - 0.5;
        p.y += turns * (s.wide > 0 ? 0.02 : 0.10) * p.x * p.x + turns * 0.5;
        float strip = 0.10 - abs(abs(p.y) - 0.74);
        float shown = smoothstep(1, 0.75, abs(p.x) / half_long) * saturate(0.75 + 0.5 * p.x / half_long);
        much *= 1 - 0.42 * Edge(strip, max(s.pixel, 0.03)) * saturate(0.2 / s.pixel) * shown * (0.5 + grit) * left;
    }
    much = lerp(1, much, left);
    return float4(saturate(lerp(inside, lerp(kept.rgb, base, left) * much, open)), kept.a);
}
)";

// How a picture lies on the street: where in its height the first lane begins and how much of it one takes, none for
// a height of 0; painted, when so much of it is markings that nothing in it may be moved. With 2 there it is San Diego's
// picture for the sides of streets, their lines and kerbs above each other, and the first two are where the kerbs are
struct Kind {
    float first, lane, painted;
};
constexpr Kind kPlain{0, 0, 0}, kPainted{0, 0, 1}, kSides{0.28f, 0.595f, 2}, kTwoLanes{0, 0.5f, 0}, kOneLane{0, 1, 0};
// Tokyo's have the kerb and its line at the top
constexpr Kind kKerbTwo{0.1f, 0.45f, 0}, kKerbThree{0.1f, 0.3f, 0}, kKerbOne{0.1f, 0.9f, 0}, kWideKerb{0.23f, 0.77f, 0};

struct Known {
    uint64_t key;  // as texturedumper::Key
    Kind kind;
};
constexpr Known kKnown[] = {
    {0xde6c7e9d882749d5, kSides},     {0x33a43350b3f4b4e8, kPainted},  {0x07999bfa4e8f6d67, kPlain},
    {0x07c8447ec978c8e6, kPlain},     {0x0bdd8710288d6863, kPlain},    {0x1976689abe181fac, kPlain},
    {0x2a2af39e5c156baf, kPlain},     {0x63becf4b819ac3c1, kPlain},    {0x83d30289a09c46f7, kPlain},
    {0x8b268dbf0f7051fc, kPlain},     {0xa73e7ec58d9ffb43, kPlain},    {0xd9db77b2cc6a1ab1, kPlain},
    {0xec7c2c824b221b12, kPlain},     {0xfca13c0500a1a978, kPlain},    {0x0516dfe3905dcf1c, kPainted},
    {0x0c9b02d7fb27b08d, kPainted},   {0x0e5533901d399592, kPainted},  {0x15e38593cf376ff6, kPainted},
    {0x18ddfe1f32d2f81e, kPainted},   {0x1fcd90025948b7c1, kPainted},  {0x20bc98150ff7ca22, kPainted},
    {0x4ca61ebc90ebbc86, kPainted},   {0x4e0a080057b59806, kPainted},  {0x56cc19c019158425, kPainted},
    {0x76bdf18707cc900d, kPainted},   {0x7761eb80ba461718, kPainted},  {0x7fa776efbe2f6224, kPainted},
    {0x8211b8d2c3a53c51, kPainted},   {0x84bae2e15314a4e1, kPainted},  {0x8919ee4f7995cc94, kPainted},
    {0x9483749284ef0619, kPainted},   {0xa0e9d60e4b2bf854, kPainted},  {0xa8a73f0ff8b55fd0, kPainted},
    {0xd17ffe0f59b38ae5, kPainted},   {0xdd29876ca69e675a, kPainted},  {0xdd8e119154a87de2, kPainted},
    {0xfef904d5532b3b5c, kPainted},   {0x04474f669b034983, kTwoLanes}, {0x08116d6993e7e546, kTwoLanes},
    {0x0e20559356c2c051, kTwoLanes},  {0x0f4ead625aa303e5, kTwoLanes}, {0x114f01769f276859, kTwoLanes},
    {0x1ad2e6f1979bb2e0, kTwoLanes},  {0x1bc35df2b32e8e98, kTwoLanes}, {0x21286d27c817e2e8, kTwoLanes},
    {0x27a30202c32279cf, kTwoLanes},  {0x28f56771b2f53350, kTwoLanes}, {0x29561f08067f45e3, kTwoLanes},
    {0x2e1eaa580592a3f7, kTwoLanes},  {0x332a919c2e46b477, kTwoLanes}, {0x35287e5060dc60c6, kTwoLanes},
    {0x373fe281e6ded48b, kTwoLanes},  {0x4325d6c291024322, kTwoLanes}, {0x45871a9c24514afe, kTwoLanes},
    {0x46bce9cf536156d9, kTwoLanes},  {0x49e39230ae9957e9, kTwoLanes}, {0x4c0aae4688c152c0, kTwoLanes},
    {0x5153515b471631dd, kTwoLanes},  {0x5c9d6454379d2a94, kTwoLanes}, {0x6608df1d8f5e883e, kTwoLanes},
    {0x68acd1d0ba188b9a, kTwoLanes},  {0x6b65b2250b3a4ba0, kTwoLanes}, {0x73d5eca8f49e72f6, kTwoLanes},
    {0x76514129008b9f81, kTwoLanes},  {0x79e4db3f855c6005, kTwoLanes}, {0x8bf1bbe1387d9fab, kTwoLanes},
    {0x91feccdad06a63c9, kTwoLanes},  {0x986def1d93415e9a, kTwoLanes}, {0x99ea3d01dc59f75f, kTwoLanes},
    {0x9be8c61c4cab83c3, kTwoLanes},  {0x9bfac92eca6888d6, kTwoLanes}, {0x9c0cc2d1aab6ae9f, kTwoLanes},
    {0x9c8dfdabe65ebf4b, kTwoLanes},  {0x9dfaa29f588ef94b, kTwoLanes}, {0xa14f12114c8103b6, kTwoLanes},
    {0xa3a2db375452920e, kTwoLanes},  {0xa8f25d7877d98f5a, kTwoLanes}, {0xae9713b3f4b4bfaf, kTwoLanes},
    {0xb08f079004272559, kTwoLanes},  {0xb4b5eabad518405c, kTwoLanes}, {0xbfe42d0f6dd1c32c, kTwoLanes},
    {0xc4bb008c59f43d50, kTwoLanes},  {0xc4caa9f2b771b2e8, kTwoLanes}, {0xc5bae6a02bf80c27, kTwoLanes},
    {0xcdf21d45753a0003, kTwoLanes},  {0xcf9268ff2a7ce192, kTwoLanes}, {0xd0ec643b0f0c535d, kTwoLanes},
    {0xd843d82e655de94a, kTwoLanes},  {0xd9cdc8a878bac119, kTwoLanes}, {0xddeceb3f992a0804, kTwoLanes},
    {0xe40a2f3fb8671f1c, kTwoLanes},  {0xe74608279702bcfd, kTwoLanes}, {0xf1d9bf69e8514785, kTwoLanes},
    {0xf70aa6dd3920896e, kTwoLanes},  {0xfaeac8cba4bd35d0, kTwoLanes}, {0xfb6f51c918a73cea, kTwoLanes},
    {0xfbca373b82212be7, kTwoLanes},  {0xfc2d238f7c1593fd, kTwoLanes}, {0xfdba0c499cece57f, kTwoLanes},
    {0xff937f2d1920ecf5, kTwoLanes},  {0x176294c2e1eed698, kOneLane},  {0x2cc2da583b5de1e8, kOneLane},
    {0x350841fd2a32c8b2, kOneLane},   {0x45a753e873a0f9bc, kOneLane},  {0x4e2525e7ef9e958a, kOneLane},
    {0x4ef66389e7cab14e, kOneLane},   {0x8c90a359d2827ee1, kOneLane},  {0x94036020d6159f0c, kOneLane},
    {0x95c6a548893bd104, kOneLane},   {0x9f79898b00dcb908, kOneLane},  {0xa06d16f4900aa718, kOneLane},
    {0xa3aefd0a576a9071, kOneLane},   {0xb3a61d521661099c, kOneLane},  {0xb78ce93a527194e4, kOneLane},
    {0xb8f4608c643a948b, kOneLane},   {0xbd216f1d01926db7, kOneLane},  {0xcf99af688f6f7dc5, kOneLane},
    {0xfb50b2ed95662fc2, kOneLane},   {0xd7f02eb7b4467aa5, kKerbTwo},  {0xeb7d319936df1dca, kKerbTwo},
    {0xcdcdefd2bb49209f, kKerbThree}, {0x224fa1112b2e861a, kKerbOne},  {0xea5fb742f35d2af2, kKerbOne},
    {0x6506be4562bef12d, kWideKerb},  {0xa99fddabed18b697, kWideKerb},
};

// on the game's thread. The game loads others in the place of those left behind
std::map<std::pair<uint32_t, uint64_t>, const Known*> g_found;  // by address and the first pixels

const Known* Find(const gpu::State& state) {
    gpu::TextureDesc d;
    if (!gpu::DescribeStage(state, 0, d) || d.cube) return nullptr;
    const void* pixels = kernel::HostPtr(d.data);
    const uint32_t size = gpu::LevelSize(d, 0);
    const std::pair place{d.data, gpu::Hash(pixels, std::min(size, 256u))};
    if (auto at = g_found.find(place); at != g_found.end()) return at->second;
    const uint32_t shape[] = {d.format, d.width, d.height};
    const uint64_t key = gpu::Hash(pixels, size, gpu::Hash(shape, sizeof(shape)));
    const Known* known = std::ranges::find(kKnown, key, &Known::key);
    if (g_found.size() > 4096) g_found.clear();
    return g_found[place] = known != std::end(kKnown) ? known : nullptr;
}

// the city is drawn without vertex programs, and the street with nothing in the last two textures
bool CanBe(const gpu::State& s) {
    return s.textures[0] && !s.textures[2] && !s.textures[3] && !(s.vs && !s.vs->program.empty()) &&
           s.rs[gpu::kRsZEnable];
}

bool g_changed = false;
std::array<std::array<float, 4>, 5> g_kept;

bool Put(std::string& in, std::string_view what, std::string_view by) {
    const size_t at = in.find(what);
    if (at == std::string::npos) return false;
    in.replace(at, what.size(), by);
    return true;
}

}  // namespace

namespace worn_road {

void BeforeDraw(gpu::State& state) {
    const Known* known = effects::g_worn_road && CanBe(state) ? Find(state) : nullptr;
    g_changed = known != nullptr;
    if (!g_changed) return;
    std::copy_n(state.vsc.begin() + kMark, g_kept.size(), g_kept.begin());
    state.vsc[kMark] = {kMarked, known->kind.first, known->kind.lane, known->kind.painted};
    // the axes of the world and its middle, as the camera sees them
    const std::array<float, 16>& view = state.transforms[kView];
    for (size_t i = 0; i < 3; i++)
        state.vsc[kMark + 1 + i] = {view[i * 4], view[i * 4 + 1], view[i * 4 + 2], view[12 + i]};
    // how deep it is broken, with how much water, and how far along the ground the sun's or the moon's light goes for
    // each metre down
    const scene::Vec3 way = sun_moon::Now().lights;
    const float down = std::max(way[1], 0.4f);
    state.vsc[kMark + 4] = {real_depth::Strength(), weather::Ground(), way[0] / down, way[2] / down};
}

void AfterDraw(gpu::State& state) {
    if (g_changed) std::ranges::copy(g_kept, state.vsc.begin() + kMark);
    g_changed = false;
}

uint32_t Variant(const gpu::State& state) { return state.vsc[kMark][0] == kMarked && CanBe(state) ? kVariant : 0; }

std::string Vertex(std::string hlsl) {
    Put(hlsl, "    o.tc2 = oT2;\n", "    o.tc2 = float4(vp, 1);\n");
    return hlsl;
}

std::string Pixel(std::string hlsl) {
    const std::string_view first = "float4 t0 = tex0.Sample(smp0, ", last = ");\n";
    const size_t at = hlsl.find(first), end = at == std::string::npos ? at : hlsl.find(last, at);
    if (end == std::string::npos) return hlsl;
    const std::string uv = hlsl.substr(at + first.size(), end - at - first.size());
    hlsl.insert(end + last.size(), "t0 = Worn(" + uv + ", i.tc2.xyz);\n");
    Put(hlsl, "float4 main(", std::string(kHlsl) + "float4 main(");
    return hlsl;
}

}  // namespace worn_road
