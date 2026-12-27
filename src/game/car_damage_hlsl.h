#pragma once

// What car_paint.cpp writes into the pixel shaders of painted panels in place of the console's scratched picture, which
// is 256 points wide for the whole car and comes over a zone at once. The vinyl stays below. Needs what CAR_PAINT_HLSL has.
#define CAR_DAMAGE_HLSL \
    R"(
// The metal bends in the vertex program, but is lit as if it did not: this turns the way it faces, a little by its
// triangles, which are few, and more by buckles smaller than they are
float3 Bent(float3 at, float3 normal, float dent) {
    float3 flat = cross(ddx(at), ddy(at));
    float size = length(flat);
    if (dent <= 0.01 || size < 1e-9) return normal;
    flat *= (dot(flat, normal) < 0 ? -1 : 1) / size;
    float3x3 axes = float3x3(c[134].xyz, c[135].xyz, c[136].xyz);
    float3 from = mul(at - float3(c[134].w, c[135].w, c[136].w), axes);
    float2 e = float2(0.03, 0);
    float2 u = from.zy * float2(3.1, 4.7) + from.x * 1.3, v = from.xz * float2(3.7, 2.9) + from.y * 1.7;
    float a = Smooth(u), b = Smooth(v);
    float3 slope = float3(Smooth(v + e.xy) - b, Smooth(u + e.yx) - a, Smooth(u + e.xy) - a) / e.x;
    dent = saturate(dent * 1.6);
    return normalize(lerp(normal, flat, 0.15 * dent) - mul(axes, slope) * 0.13 * dent);
}
float4 Over(float4 above, float4 below) {
    float all = above.a + below.a * (1 - above.a);
    return float4((above.rgb * above.a + below.rgb * below.a * (1 - above.a)) / max(all, 1e-4), all);
}
// strokes along x in rows `apart` metres from each other, `reach` metres long at most: how much of one covers the pixel,
// and to which side of it
float2 Strokes(float2 on, float apart, float reach, float thick, float many, float pixel, float seed) {
    on.y += 0.0025 * sin(on.x * 11 + seed * 5);
    float row = floor(on.y / apart), chance = Random(float2(row, seed));
    float along = on.x / reach + chance * 9, piece = floor(along), t = along - piece;
    float luck = Random(float2(row + seed * 31, piece)), size = Random(float2(piece + 3.7, row - seed));
    if (luck > many) return 0;
    float starts = size * 0.5, ends = starts + 0.2 + 0.3 * luck / max(many, 0.01);
    float side = (on.y / apart - row - 0.5 - (chance - 0.5) * 0.6) * apart;
    float wide = thick * (0.25 + size * size) * smoothstep(starts, starts + 0.1, t) * smoothstep(ends, ends - 0.12, t);
    float cover = saturate((wide * 0.5 + pixel * 0.5 - abs(side)) / max(pixel, 1e-5)) * saturate(wide / pixel);
    return float2(cover, side < 0 ? -cover : cover);
}
// `amount` is how scratched the zone is: its colour, and in w how much of the paint it takes the place of
float4 Scratches(inout Finish f, inout float3 normal, float3 at, float amount) {
    if (amount <= 0.01) return 0;
    float3x3 axes = float3x3(c[134].xyz, c[135].xyz, c[136].xyz);
    float3 from = mul(at - float3(c[134].w, c[135].w, c[136].w), axes), faces = abs(mul(normal, axes));
    float3 by = fwidth(from);
    float pixel = clamp(max(by.x, max(by.y, by.z)), 1e-5, 0.05);
    // hits and walls run along the sides, and across the front and the rear
    float2 on = faces.y > max(faces.x, faces.z) ? from.zx : faces.x > faces.z ? from.zy : from.xy;
    float3 across = faces.y > max(faces.x, faces.z) ? float3(1, 0, 0) : float3(0, 1, 0);
    float where = Smooth(on * float2(1.7, 3.3) + 7.3) * 0.6 + Smooth(on * float2(5, 9) + 1.9) * 0.28 + Smooth(on * 26) * 0.12;
    float worn = saturate((where - 0.80 + 0.44 * amount) * 5);
    if (worn <= 0) return 0;
    // the clear coat rubbed dull, scratches of it alone, and those that go through the paint
    float fades = saturate(1.4 - pixel * 260);
    float rubbed = worn * (0.35 + 0.65 * lerp(0.45, smoothstep(0.35, 0.75, Smooth(float2(on.x * 7, on.y * 330))), fades));
    float2 fine = 0, deep = 0;
    for (int i = 0; i < 4; i++) {
        float turn = (i - 1.4) * 0.13, s = sin(turn), k = cos(turn);
        float2 way = float2(on.x * k + on.y * s, on.y * k - on.x * s);
        fine += Strokes(way, 0.0065 + 0.0021 * i, 0.22 + 0.07 * i, 0.0009, 0.75 * worn, pixel, i + 1);
        deep += Strokes(way, 0.017 + 0.006 * i, 0.40 + 0.12 * i, 0.0042, 0.42 * worn * amount, pixel, i + 11);
    }
    // where it was hit hardest the paint is off in flakes, down to the primer and to the metal within
    float core = saturate(worn * 1.7 - 0.75) * amount;
    float2 torn = on * float2(0.45, 2.2);
    float flake = Smooth(torn * 24 + 3) * 0.5 + Smooth(torn * 61) * 0.3 + Smooth(torn * 170) * 0.2;
    float edge = 0.015 + pixel * 14, off = lerp(0.95, 0.70, core);
    float chip = smoothstep(off - edge, off + edge, flake), bare = smoothstep(off + 0.07 - edge, off + 0.07 + edge, flake);
    float cut = saturate(max(deep.x, chip)), light = saturate(fine.x) * (1 - cut) * 0.45, dull = rubbed * 0.22;
    float metal = saturate(max(deep.x, bare));
    float3 colour = lerp(float3(0.075, 0.072, 0.07), float3(0.27, 0.275, 0.285), metal);
    colour = lerp(float3(0.36, 0.36, 0.37), colour, cut);
    float all = saturate(cut + light + dull);
    // bare metal shines rough, primer does not at all
    float smooth = 1 - saturate(cut + rubbed * 0.6);
    f.rough = lerp(lerp(0.55, 0.36, metal * cut), f.rough, smooth);
    f.mirror = lerp(metal * cut * 0.25, f.mirror, smooth);
    f.horizon *= 0.25 + 0.75 * smooth;
    f.straight *= 0.35 + 0.65 * smooth;
    f.grazed *= 0.35 + 0.65 * smooth;
    normal = normalize(normal + mul(axes, across) * (deep.y * 0.35 + fine.y * 0.12));
    return float4(colour, all);
}
)"
