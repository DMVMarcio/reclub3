#pragma once

// What the two ways to find bounced light share: how much of a colour counts as light, and a picture of half the size
// with which way each surface faces (FACES_HLSL) and how many metres ahead it is.
#define BOUNCE_HLSL \
    R"(
// The console's pictures hold no light, only colours up to white: a neon tube ends there as a painted wall does, and
// sends on much more than one, most of all in a vivid colour, which walls seldom have. What is dim counts for less
float3 Sent(float3 colour) {
    float most = max(colour.r, max(colour.g, colour.b));
    float vivid = 1 - min(colour.r, min(colour.g, colour.b)) / max(most, 1e-3);
    return colour * (0.25 + 0.75 * most) * (1 + (2 + 5 * vivid * vivid) * smoothstep(0.4, 0.9, most));
}

// of the whole picture, the pixel one of half its size stands for
float2 Whole(float2 half_) { return clamp(floor(half_) * 2 + 0.5, first, last); }
)"
