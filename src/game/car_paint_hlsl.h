#pragma once

// What car_paint.cpp writes into the console's pixel shaders: how each material of a car answers to light. Its constants
// are the first of the vertex program's: c0 the city's colour, c1 the eye and the count of lamps, then three for each lamp
#define CAR_PAINT_HLSL \
    R"(
struct Finish {
    float rough;   // of the outermost layer
    float mirror;  // how much it reflects when seen straight
    float under;   // how much of the light its own colour returns, spread wide
    float straight, grazed;  // times the console's reflection
    float horizon;           // how much of the lit city it shows
    float most;              // that lamps add to it: headlights right behind leave its shape to be seen
};
// by material: other, paint, carbon fibre, chrome, glass, plastic, rubber and lamps
static const Finish FINISHES[8] = {
    {0.5, 0, 0, 1, 1, 0, 0},              {0.18, 0.05, 0.6, 0.7, 1.7, 1.6, 0.8}, {0.16, 0.05, 0.3, 0.8, 1.6, 1.6, 0.8},
    {0.22, 0.5, 0, 1, 1, 0.5, 1.5},       {0.12, 0.06, 0, 0.8, 1.6, 0.8, 0.8},   {0.4, 0.04, 0.2, 0.8, 1.3, 0.3, 0.3},
    {0.6, 0.03, 0.15, 0.8, 1.2, 0, 0.1},  {0.14, 0.06, 0, 0.8, 1.4, 0.5, 0.8}};
static const float STREET = 14, FRONT = 5;  // metres from a car to what lines the street, and that a front is wide
float Lobe(float alpha, float along) {
    float a = alpha * alpha, d = along * along * (a - 1) + 1;
    return a / (3.1416 * d * d);
}
// times the console's own share of the reflection
float Reflects(Finish f, float3 at, float3 normal) {
    float slant = 1 - saturate(dot(normal, normalize(c[1].xyz - at)));
    return lerp(f.straight, f.grazed, slant * slant * slant);
}
float Random(float2 cell) { return frac(sin(dot(cell, float2(12.9898, 78.233))) * 43758.5453); }
float Smooth(float2 at) {
    float2 cell = floor(at), t = at - cell;
    t = t * t * (3 - 2 * t);
    return lerp(lerp(Random(cell), Random(cell + float2(1, 0)), t.x),
                lerp(Random(cell + float2(0, 1)), Random(cell + 1), t.x), t.y);
}
// the lit city along the horizon, in the colours of the lamps around, and the glow of the sky over it. Fronts some light
// and some dark stand along the street, always the same ones at a place, so that they run over a car that moves
float3 Horizon(Finish f, float3 at, float3 normal) {
    float3 eye = normalize(c[1].xyz - at), way = reflect(-eye, normal);
    float slant = 1 - saturate(dot(normal, eye)), low = (way.y - 0.06) / (way.y > 0.06 ? 0.14 : 0.08);
    float2 front = (at.xz + way.xz * (STREET / max(length(way.xz), 0.2))) / FRONT;
    float2 by = fwidth(front);
    float clear = saturate(1.5 - 2 * max(by.x, by.y));
    // what faces the sky shows far streets, where no front is told from another, and little of them
    float top = saturate(normal.y * 1.3);
    float lit = lerp(0.6, smoothstep(0.35, 0.8, Smooth(front) * 0.7 + Smooth(front * 3.1) * 0.3) * 1.6, clear * (1 - top));
    lit *= lerp(1, 0.4, top);
    float shows = f.mirror + (1 - f.mirror) * (0.14 + slant * slant * slant) * f.horizon;
    return c[0].yzw * (exp(-low * low) * lit + 0.12 * saturate(way.y * 3)) * shows;
}
float3 Shine(Finish f, float3 at, float3 normal, float3 own) {
    float3 eye = normalize(c[1].xyz - at), sum = 0;
    float alpha = f.rough * f.rough;
    for (int i = 0; i < (int)c[1].w; i++) {
        float4 lamp = c[2 + i * 3], colour = c[3 + i * 3], way = c[4 + i * 3];
        float3 to = lamp.xyz - at;
        float away = length(to);
        to /= max(away, 0.01);
        float faces = dot(normal, to);
        if (faces <= 0) continue;
        float end = saturate(1 - away / (lamp.w * 1.5));  // kShows: from a little beyond where it lights
        float light = end * end / (1 + away * away / (colour.w * colour.w)), lights = light;
        if (way.w > -1) {
            float inside = smoothstep(way.w, lerp(way.w, 1, 0.75), dot(-to, way.xyz));
            lights *= inside;
            // the bulb of a street lamp is seen from beside it, that of a headlight only from ahead
            light *= way.y < -0.9 ? saturate(inside + 0.7) : inside;
        }
        float3 middle = normalize(to + eye);
        float along = saturate(dot(normal, middle)), turned = 1 - saturate(dot(eye, middle));
        float fresnel = f.mirror + (1 - f.mirror) * turned * turned * turned * turned * turned;
        float wide = saturate(alpha + 0.15 / max(away, 1));  // a lamp is not a point
        float spot = (Lobe(wide, along) + Lobe(wide * 3, along)) * alpha / wide * fresnel * 0.5;
        float spread = Lobe(0.3, along) * f.under * 0.25 * faces;
        sum += colour.rgb * (light * saturate(faces * 4) * min(spot, 6) + lights * spread * own);
    }
    return sum / (1 + max(sum.r, max(sum.g, sum.b)) / f.most);  // all three alike, for a colour to stay itself
}
)"
