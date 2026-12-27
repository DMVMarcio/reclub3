#pragma once

// What car_paint.cpp writes into the pixel shaders of a car's broken windows, in place of the console's one picture of
// cracks, 256 points for all windows together. A car's windows have their places in it, the same ones for every car:
// left side, right side, windscreen and rear window. The picture keeps saying where glass is missing. Needs what
// CAR_PAINT_HLSL has, and the picture in tex0.
#define GLASS_DAMAGE_HLSL \
    R"(
static const float GLASS = 0.36;  // how much of what is behind it a window takes away
static const float GRAIN = 0.014;  // metres
// `at` in cells: the one there and its middle, the way to its nearest neighbour's edge, and that neighbour's middle
struct Cell {
    float2 id, middle, faces, next;
    float edge;
};
Cell Shard(float2 at, float seed) {
    Cell c;
    float2 home = floor(at), best = 0;
    float nearest = 1e9;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++) {
            float2 cell = home + float2(x, y);
            float2 to = cell + 0.1 + 0.8 * float2(Random(cell + seed), Random(cell.yx + seed + 17.3)) - at;
            if (dot(to, to) < nearest) nearest = dot(to, to), best = to, c.id = cell;
        }
    c.middle = at + best;
    c.edge = 1e9;
    c.faces = float2(1, 0);
    c.next = c.middle;
    for (int j = -2; j <= 2; j++)
        for (int i = -2; i <= 2; i++) {
            float2 cell = c.id + float2(i, j);
            float2 to = cell + 0.1 + 0.8 * float2(Random(cell + seed), Random(cell.yx + seed + 17.3)) - at;
            float2 apart = to - best;
            if (dot(apart, apart) < 1e-6) continue;
            float edge = dot(0.5 * (to + best), normalize(apart));
            if (edge < c.edge) c.edge = edge, c.faces = normalize(apart), c.next = at + to;
        }
    return c;
}
// how much a crack `wide` metres across, `away` from here, covers of a pixel that is `pixel` metres along the way to it:
// more than it does when it is thinner than one, for cracks are seen from farther than their width is
float Crack(float away, float wide, float pixel) {
    return saturate((wide * 0.5 + pixel * 0.5 - abs(away)) / pixel) * saturate(2.4 * wide / pixel);
}
float Pixel(float2 way, float2 dx, float2 dy) { return max(length(float2(dot(way, dx), dot(way, dy))), 1e-5); }
bool Missing(float2 uv) {
    float all = 0;
    for (int i = 0; i < 4; i++)
        all += tex0.SampleLevel(smp0, uv + float2(i & 1 ? 0.004 : -0.004, i & 2 ? 0.004 : -0.004), 0).a;
    return all < 4 * 0.24;
}
// what cracks spread of the lamps around, from either side of the glass and to every side
float3 Spread(float3 at, float3 normal) {
    float3 sum = 0;
    for (int i = 0; i < (int)c[1].w; i++) {
        float4 lamp = c[2 + i * 3], colour = c[3 + i * 3], way = c[4 + i * 3];
        float3 to = lamp.xyz - at;
        float away = length(to);
        to /= max(away, 0.01);
        float end = saturate(1 - away / (lamp.w * 1.5)), light = end * end / (1 + away * away / (colour.w * colour.w));
        if (way.w > -1) light *= smoothstep(way.w, lerp(way.w, 1, 0.75), dot(-to, way.xyz));
        sum += colour.rgb * light * (0.35 + 0.65 * abs(dot(normal, to)));
    }
    return sum / (1 + max(sum.r, max(sum.g, sum.b)));  // the colour stays
}
// The windscreen is two sheets with a film between them and stays whole: cracks go out from where it was hit, with
// others from one to the next around it. The rest is hardened: it breaks at once into grains, and falls out in shards
// `cracked` is how much of the pixel is cracks
float4 Broken(inout Finish f, inout float3 normal, float3 at, float2 uv, out float cracked) {
    cracked = 0;
    bool rear = uv.y > 0.5, screen = !rear && uv.x > 0.5;
    float2 metres = rear ? float2(1.3, 1.7) : screen ? 3 : 2.1;  // of the whole picture, on most cars
    float2 on = uv * metres, dx = ddx(on), dy = ddy(on), tilt = 0, bevel = 0;
    float cracks = 0, dust = 0, whole = 1, rim = 0;
    float2 grain = on / GRAIN;
    float2 grains = float2(Pixel(float2(1, 0), dx, dy), Pixel(float2(0, 1), dx, dy));
    float seen = saturate(1.6 - max(grains.x, grains.y) / 0.006);  // whether grains are told apart at all
    float crazed;
    if (screen) {
        float2 to = on - float2(0.765, 0.235) * metres;
        float away = max(length(to), 1e-4), turn = atan2(to.y, to.x) / 6.28319 + 0.5;
        float2 out_ = to / away, round = float2(-out_.y, out_.x);
        // those that go out: few by the middle, more farther out, each a little crooked and as long as it happens to be
        for (int k = 0; k < 3; k++) {
            float many = k == 0 ? 17 : k == 1 ? 31 : 53, starts = k == 0 ? 0 : k == 1 ? 0.05 : 0.16;
            float a = turn * many;
            for (int i = 0; i <= 1; i++) {
                float line_ = floor(a) + i, own = fmod(line_ + many, many), chance = Random(float2(own, k + 0.5));
                // straight from one bend to the next
                float bends = 0.0016 * abs(frac(away * (7 + 6 * chance) + chance * 9) * 4 - 2) +
                              0.012 * away * abs(frac(away * 3 + chance * 5) * 2 - 1);
                float off = (a - line_ - (chance - 0.5) * 0.7) / many * 6.28319 * away - (chance > 0.5 ? bends : -bends);
                float reach = starts + 0.15 + 1.1 * Random(float2(k + 4.1, own)) * (k == 0 ? 1 : 0.6);
                float wide = lerp(0.0036, 0.0012, saturate(away / reach)) * step(starts * (0.6 + chance), away) * step(away, reach);
                float cover = Crack(off, wide, Pixel(round, dx, dy));
                cracks = max(cracks, cover);
                bevel += round * (off < 0 ? -cover : cover);
            }
        }
        // those around, straight from one of the first to the next
        float a = turn * 17, part = floor(a);
        float across = (a - part - 0.5) / 17 * 6.28319, level = away * cos(across);
        float ring = log(max(level, 0.004) / 0.018) / log(1.25);
        for (int j = 0; j <= 1; j++) {
            float n = floor(ring) + j, chance = Random(float2(fmod(part + 17, 17) + 0.3, n));
            float place = 0.018 * pow(1.25, n + (chance - 0.5) * 0.7), off = level - place;
            float there = step(Random(float2(n + 0.6, part)), 0.95 - 0.045 * max(n, 0)) * step(0, n);
            float cover = Crack(off, lerp(0.0028, 0.0013, saturate(place * 2)) * there, Pixel(out_, dx, dy));
            cracks = max(cracks, cover);
            bevel += out_ * (off < 0 ? -cover : cover);
        }
        float2 piece = float2(fmod(part + 17, 17), floor(ring));
        tilt = (float2(Random(piece + 1.7), Random(piece.yx + 8.1)) - 0.5) * 0.09 * exp(-away * 1.5);
        crazed = exp(-away * away / (0.10 * 0.10)) + 0.14 * Smooth(on * 7 + 2);
        dust = 0.75 * exp(-away * away / (0.018 * 0.018));
    } else {
        // shards stand in the frame, longer than wide
        float2 size = rear ? float2(0.075, 0.18) : float2(0.052, 0.16);
        Cell c = Shard((on + float2(0.03 * Smooth(on * 3 + 5), 0)) / size, rear ? 3 : uv.y > 0.25 ? 11 : 23);
        float2 faces = c.faces / size;
        float per = 1 / length(faces), off = c.edge * per;
        faces *= per;
        float pixel = Pixel(faces, dx, dy);
        bool gone = Missing(c.middle * size / metres), beside = Missing(c.next * size / metres);
        whole = gone ? (beside ? 0 : saturate(0.5 - off / pixel)) : beside ? saturate(0.5 + off / pixel) : 1;
        // the thickness of the glass where it broke off catches the light
        if (gone != beside) rim = Crack(off - 0.002, 0.005, pixel);
        cracks = Crack(off, 0.0021, pixel) * !beside;
        bevel = faces * (cracks + rim);
        tilt = (float2(Random(c.id + 2.9), Random(c.id.yx + 6.1)) - 0.5) * 0.10;
        crazed = saturate(0.55 + 1.5 * (Smooth(on * 4.5 + 9) - 0.35)) * (0.7 + 0.45 * Random(c.id + 4.4));
    }
    if (whole <= 0) return 0;
    // the grains: lines close by, and the light veil they come to from afar
    float2 speck = 0;
    float lines = 0.42;
    if (seen > 0) {
        Cell g = Shard(grain, 41);
        lines = lerp(lines, Crack(g.edge * GRAIN, 0.0014, Pixel(g.faces, dx, dy)), seen);
        speck = (float2(Random(g.id + 3.3), Random(g.id.yx + 1.1)) - 0.5) * 0.12 * seen;
    }
    lines = lines * crazed * 0.85 + (screen ? 0.03 : 0.12) * crazed;
    float white = saturate(max(max(cracks, rim), max(lines, dust)));
    // which way the pieces face: along the window, in the city's directions
    float turned = dx.x * dy.y - dx.y * dy.x;
    if (abs(turned) > 1e-12) {
        float3 px = ddx(at), py = ddy(at);
        float3 u = normalize((px * dy.y - py * dx.y) / turned), v = normalize((py * dx.x - px * dy.x) / turned);
        float2 way = tilt + speck * crazed + bevel * 0.5;
        normal = normalize(normal + u * way.x + v * way.y);
    }
    // a crack spreads the light that falls on it, the glass between them mirrors it
    f.rough = lerp(f.rough, 0.45, white);
    cracked = white;
    f.horizon *= 1 - 0.6 * white;
    return float4(lerp(float3(0.03, 0.035, 0.035), float3(0.68, 0.695, 0.68), white), lerp(GLASS, 0.92, white) * whole);
}
)"
