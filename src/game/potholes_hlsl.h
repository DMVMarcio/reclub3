#pragma once

// Where old asphalt has broken out, and how deep: worn_road.cpp digs there, and materials.cpp has rain stand in it, so
// both take the place in the city alone.
#define POTHOLES_HLSL                                                                                                  \
    R"(
struct Hole {
    float2 middle, turn;  // in the world, x and z in metres; the way it is long
    float size, deep;     // metres, half across and down; none for a size of 0
};
float HoleRandom(int2 cell) {
    uint n = uint(cell.x) * 1597334677u ^ uint(cell.y) * 3812015801u;
    n = (n ^ (n >> 15)) * 2246822519u;
    return float((n ^ (n >> 13)) & 0xFFFFFF) / 16777215;
}
float HoleNoise(float2 p) {
    float2 cell = floor(p), f = p - cell;
    f = f * f * (3 - 2 * f);
    int2 c = int2(cell);
    return lerp(lerp(HoleRandom(c), HoleRandom(c + int2(1, 0)), f.x),
                lerp(HoleRandom(c + int2(0, 1)), HoleRandom(c + 1), f.x), f.y);
}
// the one that may reach the place. More of them where the street is in a worse state
Hole FindHole(float2 at) {
    static const float APART = 7;
    Hole found = (Hole)0;
    float nearest = 1.7;
    for (int i = 0; i < 4; i++) {
        int2 cell = int2(floor(at / APART - 0.5)) + int2(i & 1, i >> 1);
        if (HoleRandom(cell + 601) > 0.9 * smoothstep(0.35, 0.75, HoleNoise(cell / 9.0 + 60))) continue;
        Hole one;
        one.middle = (cell + 0.5 + 0.6 * (float2(HoleRandom(cell + 611), HoleRandom(cell - 611)) - 0.5)) * APART;
        one.size = 0.26 + 0.44 * pow(HoleRandom(cell + 617), 2);
        one.deep = 0.08 + 0.12 * one.size;
        sincos(HoleRandom(cell + 619) * 3.14, one.turn.y, one.turn.x);
        float far = length(at - one.middle) / one.size;
        if (far > nearest) continue;
        nearest = far;
        found = one;
    }
    return found;
}
// from its middle, 1 at its ragged edge
float HoleFar(Hole hole, float2 at) {
    float2 p = at - hole.middle;
    p = float2(dot(p, hole.turn) / 1.35, dot(p, float2(-hole.turn.y, hole.turn.x)));
    return length(p) / hole.size + 0.75 * (HoleNoise(at / 0.31 + 5) - 0.5) + 0.3 * (HoleNoise(at / 0.09) - 0.5);
}
float HoleDepth(Hole hole, float2 at) { return hole.deep * (1 - smoothstep(0.8, 1, HoleFar(hole, at))); }
// how far under the street water stands in it, by how wet the ground is
float HoleWater(Hole hole, float wet) { return hole.deep * lerp(1.05, 0.2, wet); }
)"
