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
static const float TUBE = 1.2, TUBES = 14;  // metres from its middle to its ends, and how bright one is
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
// The garage: a dark ceiling with the tubes on it, walls that are lightest at the height of the eyes and the floor
// they shine on. What it adds is how much of it the clear coat shows
static const float CEILING = 4.5, WALLS = 7;  // metres
float3 Room(Finish f, float3 at, float3 normal) {
    float3 eye = normalize(c[1].xyz - at), way = reflect(-eye, normal);
    float slant = 1 - saturate(dot(normal, eye));
    float shows = f.mirror + (1 - f.mirror) * (0.03 + 0.97 * slant * slant * slant * slant * slant);
    float turns = length(fwidth(way));  // within a pixel
    float3 tubes = 0;
    for (int i = 0; i < (int)c[1].w; i++) {
        float4 lamp = c[2 + i * 3], colour = c[3 + i * 3], along = c[4 + i * 3];
        if (along.w > -2.5 || dot(lamp.xyz - at, normal) < -0.5) continue;
        // where the way to it passes nearest to the tube
        float3 to = lamp.xyz - at;
        float a = dot(way, along.xyz), b = dot(way, to), e = dot(along.xyz, to);
        float on = clamp((a * b - e) / max(1 - a * a, 1e-3), -TUBE, TUBE);
        float3 there = to + along.xyz * on;
        float away = max(dot(there, way), 0.05), off = length(there - way * dot(there, way));
        if (dot(there, way) <= 0) continue;
        // rougher paint, and paint that turns away within a pixel, spreads the same light wider
        float wide = 0.1, soft = away * (f.rough * f.rough * 1.6 + 0.6 * turns);
        tubes += colour.rgb * (smoothstep(wide + soft, max(wide - soft, 0), off) * wide / (wide + soft));
    }
    float up = way.y / max(length(way.xz), 0.05), top = (CEILING - at.y) / WALLS;
    float wall = up > 0 ? lerp(0.95, 0.30, saturate(up / top)) : 0.95;
    float room = lerp(wall, 0.08, smoothstep(top * 0.9, top * 1.15, up));
    room = lerp(room, lerp(0.16, 0.45, saturate(-way.y)), smoothstep(0.12, 0.24, -up));  // the floor, dark by the walls
    // the console's own reflection has the room in it already, which is most of what chrome shows
    float3 sum = (tubes * TUBES + room * float3(1, 0.95, 0.9)) * shows * (f.horizon / 1.6);
    return sum / (1 + max(sum.r, max(sum.g, sum.b)) / f.most);
}
// beads of water in cells of `size` metres: which way each leans over the surface, and where one is
float3 Beads(float2 at, float size, float left) {
    float2 cell = floor(at / size), t = frac(at / size) - 0.5;
    float wide = 0.2 + 0.28 * Random(cell + 0.7);
    t = (t - (float2(Random(cell + 3.1), Random(cell + 5.9)) - 0.5) * (1 - 2 * wide)) / wide;
    float away = dot(t, t);
    return away < 1 && Random(cell + 9.3) > 0.45 ? float3(t * (0.4 + away), 1) * left * saturate(2.5 - 2.5 * away) : 0;
}
// water that has gathered and runs down, a drop with its trail in each column
float3 Runs(float2 at, float left) {
    static const float WIDE = 0.05, LONG = 0.42;
    float column = floor(at.x / WIDE), chance = Random(float2(column, 2.3));
    float down = at.y / LONG + c[0].x * (0.10 + 0.22 * chance) + chance * 7, t = frac(down);
    float seed = Random(float2(column, floor(down)));
    float x = (frac(at.x / WIDE) - 0.5 - (seed - 0.5) * 0.4 - 0.10 * sin(at.y * 45 + seed * 6)) * WIDE;
    float wide = lerp(0.0065, 0.0025, saturate(t * 5)), across = x / wide;
    return abs(across) < 1 && t < 0.35 + 0.5 * seed && seed > 0.35 ? float3(across, t < 0.02 ? -0.6 : 0, 1) * left : 0;
}
// rain on a panel: turns the way it faces where water stands on it, and tells how much does
float Wet(inout Finish f, float3 at, inout float3 normal) {
    // the place on the piece itself, for the drops to go along with it
    float3 from = at - float3(c[134].w, c[135].w, c[136].w);
    float3x3 axes = float3x3(c[134].xyz, c[135].xyz, c[136].xyz);
    float3 lengths = float3(length(float3(axes[0].x, axes[1].x, axes[2].x)), length(float3(axes[0].y, axes[1].y, axes[2].y)),
                            length(float3(axes[0].z, axes[1].z, axes[2].z)));
    from = mul(from, axes) / lengths;
    float3 faces = mul(normal, axes) / lengths;
    float3 by = fwidth(from);
    float pixel = max(by.x, max(by.y, by.z));
    float3 water, lean;
    float up = abs(faces.y);
    if (up > 0.75) {
        water = Beads(from.xz * 0.94 + from.zx * 0.34, 0.029, saturate(1.6 - 40 * pixel)) + Beads(from.zx * 0.83 + from.xz * 0.55, 0.013, saturate(1.3 - 130 * pixel));
        lean = float3(water.x, 0, water.y);
    } else {
        bool side = abs(faces.x) > abs(faces.z);
        float2 on = side ? from.zy : from.xy;
        water = Beads(on * 0.94 + on.yx * 0.34, 0.025, saturate(1.6 - 45 * pixel)) + Beads(on.yx * 0.83 + on * 0.55, 0.012, saturate(1.3 - 130 * pixel));
        float3 runs = Runs(on, saturate(1.6 - 70 * pixel));
        water = lerp(water, runs, runs.z);
        lean = side ? float3(0, water.y, water.x) : float3(water.xy, 0);
    }
    lean = mul(axes, lean / lengths);
    normal = normalize(normal + (lean - normal * dot(lean, normal)) * 0.9);
    // a film between them makes it smooth
    f.rough *= 0.7;
    f.mirror = max(f.mirror, 0.07) * 1.3;
    f.horizon = max(f.horizon * 1.25, 0.6);
    f.most *= 1.2;
    return saturate(water.z);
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
        bool tube = way.w < -2.5;  // seen by Room, as what it is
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
        float spot = tube ? 0 : (Lobe(wide, along) + Lobe(wide * 3, along)) * alpha / wide * fresnel * 0.5;
        float spread = Lobe(0.3, along) * f.under * 0.25 * faces;
        sum += colour.rgb * (light * saturate(faces * 4) * min(spot, 6) + lights * spread * own);
    }
    return sum / (1 + max(sum.r, max(sum.g, sum.b)) / f.most);  // all three alike, for a colour to stay itself
}
)"
