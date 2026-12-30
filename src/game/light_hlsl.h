#pragma once

// light_sources::Light in HLSL, and how much of its light a surface gets, for the passes that add up lights
#define LIGHT_HLSL \
    R"(
struct Light {
    float3 lamp; float reach;
    float3 colour; float city;
    float3 direction; float cone;
    float ground; float core; float casts; float follow;
};

static const float LAMP = 0.25;  // metres from the middle of a street lamp to its edge, which makes shadows soft
static const float WIDTH = 0.5;  // half of the distance between a car's two lamps

// a street lamp, as opposed to a headlight
bool Hangs(Light l, float3 up) { return dot(l.direction, up) < -0.9; }

// one of sixteen points of it for each of 4 x 4 pixels
float3 Shining(Light l, float3 up, float2 pixel) {
    bool hangs = Hangs(l, up);
    // one that shines all around has no direction, and is taken for as wide as a street lamp
    float3 across = cross(l.direction, hangs ? float3(0, 0, 1) : up);
    float long_ = length(across);
    across = long_ > 0.01 ? across / long_ : float3(1, 0, 0);
    return l.lamp + across * (Turn(pixel) * 2 - 0.94) * (hangs || l.cone <= -1 ? LAMP : WIDTH);
}

// what is left of a light where something is in its way. A street lamp's is painted on the city too: what is taken from
// there is kept as less than nothing. Cars have none of it painted on them
float Shaded(Light l, float3 up, float4 kept) {
    return Hangs(l, up) ? 1 - l.casts * (kept.a < 0.75 ? 2 : 1) : 1 - l.casts;
}

// kept: which way the surface at a place faces, and in alpha 0 for no surface, 0.5 for the city's, 1 for others
float Amount(Light l, float3 up, float3 at, float4 kept) {
    float3 to = l.lamp - at;
    float distance = length(to);
    if (distance > l.reach) return 0;
    to /= max(distance, 1e-3);
    float3 normal = normalize(kept.xyz * 2 - 1);
    float faces = saturate((dot(normal, to) + 0.15) / 1.15);
    float end = distance / l.reach;
    end = saturate(1 - end * end * end * end);
    float amount = faces * end * end / (1 + distance * distance / (l.core * l.core));
    if (l.cone > -1) amount *= smoothstep(l.cone, lerp(l.cone, 1, 0.75), dot(-to, normalize(l.direction)));
    if (kept.a < 0.75) amount *= l.city * lerp(1, l.ground, smoothstep(0.6, 0.9, dot(normal, up)));
    return amount;
}

// a surface's own colour, as far as a picture taken in the dark tells it. The road is darker in it than walls, which
// have the light of windows and signs painted on them
float3 Own(float3 seen, float faces_up) {
    return seen / (max(seen.r, max(seen.g, seen.b)) + lerp(0.3, 0.14, smoothstep(0.6, 0.9, faces_up)));
}
)"
