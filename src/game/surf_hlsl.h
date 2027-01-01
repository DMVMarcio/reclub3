#pragma once

// The waves that run up a beach and back, for water.cpp to draw the strip of the city that they come and go on. After
// WAVES_HLSL, whose Hills they are made with.
//
// SurfAt: `world` is a place of the beach, x and z in metres, `up` the way from the sea to the land, `deep` how many metres
// it is from where the strip begins, in the sea, `wide` how many the strip has, `pixel` the metres one covers. The strip
// is made of straight pieces: `up` and `wide` have to be the same in all of them, or the foam would break between two.
#define SURF_HLSL                                                                                                      \
    R"(
struct Surf {
    float foam;
    float water;  // whether it is under water, 0 to 1
    float wet;    // and how wet the sand is where it is not
};
Surf SurfAt(float2 world, float2 up, float deep, float wide, float seconds, float pixel) {
    static const float EVERY = 6.5, LASTS = 1.45;  // seconds from a wave to the next, and how many of those one is there
    Surf s = (Surf)0;
    // it does not come to all of the beach at once
    float now = seconds / EVERY + 0.55 * Hills(world / 47).x + 0.12 * Hills(world / 13).x;
    float ragged = 0.35 * Hills(world / 1.7).x + 0.16 * Hills(world / 0.55).x;
    float base = 0.07 * wide;
    for (int i = 0; i < 4; i++) {
        float which = floor(now) - i, age = (now - which) / LASTS, t = saturate(age);
        float size = Lean(int2(int(which), 7)).x;
        float reach = wide * clamp(0.50 + 0.17 * size + 0.22 * Hills(world / 8 + which * 3.7).x, 0.2, 0.86);
        // thrown up the slope, it slows down, stops and runs back
        float run = pow(t, 0.72), tip = base + (reach - base) * 4 * run * (1 - run);
        float under = tip + ragged * smoothstep(0, 2, tip - base) - deep;
        [branch] if (age < 1) {
            s.water = max(s.water, smoothstep(-0.03, 0.22, under));
            // the foam goes with the water. It is thick at the front of a wave that comes, and what is left behind opens
            // into lace
            float2 at = world - up * (tip - base) * 0.75 + which * 5.3;
            float3 coarse = Hills(at / 0.62), fine = Hills(at / 0.21 + coarse.yz * 0.25);
            // bubbles, as far as a pixel is small enough for them
            float small = Hills(at / 0.075).x * saturate(1.4 - pixel / 0.03);
            float tiny = Hills(at / 0.026 + 3.1).x * saturate(1.4 - pixel / 0.011);
            float lace = 1 - abs(coarse.x * 1.5 + 0.5 * fine.x) * 1.9 + 0.42 * small + 0.2 * tiny;  // lines between holes
            float clot = 0.5 + 0.7 * coarse.x + 0.55 * fine.x + 0.4 * small + 0.2 * tiny;
            float far = saturate(pixel / 0.35);
            lace = lerp(lace, 0.5, far);
            clot = lerp(clot, 0.5, far);
            float born = smoothstep(0, 0.10, t), behind = max(under, 0);
            float front = exp(-behind / (0.30 + 1.3 * t)) * (1 - smoothstep(0.55, 1, t));
            float left = 0.85 * exp(-behind / (1.2 + 5 * t)) * (1 - smoothstep(0.35, 1, t));
            float foam = max(smoothstep(0.90 - front, 1.35 - front, clot), smoothstep(0.98 - left, 1.55 - left, lace));
            foam *= saturate(0.80 + 0.45 * small + 0.55 * tiny);
            // a thin milk is left between them
            foam = max(foam, 0.28 * max(front, left) * (0.7 + coarse.x));
            s.foam = max(s.foam, foam * born * smoothstep(-0.03, 0.08, under));
        }
        // the sand shines where one was, and dries
        float gone = (now - which) * EVERY - 0.38 * LASTS * EVERY;
        if (gone > 0) s.wet = max(s.wet, smoothstep(-0.2, 0.9, reach + ragged - deep) * exp(-gone / 7));
    }
    s.water = max(s.water, smoothstep(0.3, -0.1, deep - base));
    s.wet = max(s.wet, s.water);
    return s;
}
)"
