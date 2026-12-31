#pragma once

// What car_paint.cpp writes into the console's pixel shaders: how each material of a car answers to light. Its constants
// are the first of the vertex program's: c0 how far water has run and the city's colour, c1 the eye and the count of lamps,
// with a fraction for how fast the camera goes, then three for each lamp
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
// Drops of up to `size` metres that stand on a surface: which way each leans over it, and how much of the pixel is one.
// Many are small and few are large, and what is less than two pixels wide is left to the shine of the whole. Each falls,
// stays for some seconds and is gone, for another to fall elsewhere
float3 Beads(float2 at, float size, float chance, float pixel) {
    float2 cell = floor(at / size), t = frac(at / size) - 0.5;
    float stays = Random(cell + 2.9), turn = c[0].x * (0.05 + 0.09 * stays) + stays * 23, passed = frac(turn);
    cell += floor(turn) % 61 * 0.37;
    float big = Random(cell + 0.7), wide = 0.16 + 0.30 * big * big;
    wide *= smoothstep(0, 0.03, passed) * (1 - smoothstep(0.8, 1, passed));
    if (wide < 0.02) return 0;
    if (Random(cell + 9.3) > chance) return 0;
    t = (t - (float2(Random(cell + 3.1), Random(cell + 5.9)) - 0.5) * (1 - 2 * wide)) / wide;
    float away = length(t), pixels = wide * size / pixel;
    if (away >= 1) return 0;
    return float3(t * (0.3 + 0.9 * away * away), 1) * saturate(pixels - 0.9) * saturate((1 - away) * pixels);
}
// all that stand on it. Pushed about, neither their rows nor their round shapes are told
float3 Standing(float2 at, float left, float pixel) {
    float2 pushed = at + (float2(Smooth(at * 41), Smooth(at * 41 + 17)) - 0.5) * 0.016;
    pushed += (float2(Smooth(at * 190), Smooth(at * 190 + 31)) - 0.5) * 0.0035;
    // some of the panel holds more than the rest
    float chance = left * (0.4 + 0.6 * smoothstep(0.3, 0.7, Smooth(at * 6 + 5)));
    float3 large = Beads(pushed * 0.94 + pushed.yx * float2(0.34, -0.34), 0.044, 0.6 * chance, pixel);
    float3 middle_ = Beads(pushed.yx * 0.83 + pushed * float2(0.55, -0.55) + 3.7, 0.024, 0.8 * chance, pixel);
    float3 small_ = Beads(pushed * 0.6 + pushed.yx * float2(-0.8, 0.8) + 8.1, 0.012, 0.9 * chance, pixel);
    return large.z > 0 ? large : middle_.z > 0 ? middle_ : small_;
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
// rain on a panel: turns the way it faces where water stands on it, and tells how much brighter or darker that is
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
    // a car that goes fast has its water blown back
    float3 water, lean;
    float fast = frac(c[1].w), up = abs(faces.y), holds = c[50].x;  // kState of car_paint.cpp
    if (up > 0.75) {
        water = Standing(from.xz, (1 - 0.6 * fast) * holds, pixel);
        float3 runs = Runs(float2(from.x, -from.z), saturate(1.6 - 70 * pixel) * smoothstep(0.15, 0.5, fast) * step(0.3, holds));
        water = lerp(water, runs, runs.z);
        lean = float3(water.x, 0, water.y);
    } else {
        bool side = abs(faces.x) > abs(faces.z);
        float2 on = side ? from.zy : from.xy;
        water = Standing(on, 0.8 * holds, pixel);
        float3 runs = Runs(on + float2(side ? on.y * fast * 1.6 : 0, 0), saturate(1.6 - 70 * pixel) * step(0.3, holds));
        water = lerp(water, runs, runs.z);
        lean = side ? float3(0, water.y, water.x) : float3(water.xy, 0);
    }
    lean = mul(axes, lean / lengths);
    lean -= normal * dot(lean, normal);
    // a drop is a lens: what is over it shows at its foot, and its head is dark
    float3 eye = normalize(c[1].xyz - at);
    float shade = dot(lean, normalize(eye - float3(0, 1.6, 0)));
    // the film is not even, and bends what the whole panel shows
    float2 waves = float2(Smooth(from.xz * 13 + from.y * 9), Smooth(from.zx * 13 + from.y * 9 + 23)) - 0.5;
    float3 bent = float3(waves.x, 0, waves.y) * 0.09 * holds * saturate(1.5 - 25 * pixel);
    normal = normalize(normal + lean * 0.9 + bent - normal * dot(bent, normal));
    // a film between them makes it smooth
    f.rough *= lerp(1, 0.7, holds);
    f.mirror = lerp(f.mirror, max(f.mirror, 0.07) * 1.3, holds);
    f.horizon = lerp(f.horizon, max(f.horizon * 1.25, 0.6), holds);
    f.most *= lerp(1, 1.2, holds);
    return clamp(shade * 0.75, -0.5, 1);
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
