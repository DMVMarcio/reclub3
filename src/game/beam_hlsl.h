#pragma once

// After LIGHT_HLSL and VIEW_HLSL: what the air on the way to a place sends of a lamp's light. `up` is the world's, as the
// camera sees it, and `thick` how much the air has in it.
#define BEAM_HLSL \
    R"(
static const int BEAM_STEPS = 6;
static const float BULB = 2.6;   // metres around a lamp over which its light no longer grows
static const float FADES = 90;   // metres over which the air takes most of a beam on its way here

// of the whole picture, the pixel one of half its size stands for
float2 Whole(float2 half_) { return clamp(floor(half_) * 2 + 0.5, first, last); }

// how the lamp's light is spread around it
float Spread(Light l, float3 from) {
    if (l.cone < -1) return 0.6;
    float along = dot(from, normalize(l.direction));
    // tighter than what the surfaces get, whose edge lies too far out for a beam to have a shape
    if (Hangs(l, up)) return smoothstep(0.55, 0.92, along);
    float beam = smoothstep(0.8, 0.99, along);
    return 0.2 * smoothstep(0.55, 0.9, along) + 1.6 * beam * beam;
}

// `lit`: one of the places the light comes from, the more often the more of it does. Whether the lamp is seen from there
// tells, over neighbouring pixels, how much of the beam is left
float Beam(Light l, float3 place, float2 pixel, out float3 lit) {
    lit = 0;
    float far = min(length(place), 400);
    float3 way = normalize(place);
    // where the way passes closest to the lamp, and the part of it that is in its reach
    float nearest = dot(way, l.lamp), apart2 = max(dot(l.lamp, l.lamp) - nearest * nearest, 0);
    float inside = l.reach * l.reach - apart2;
    if (inside <= 0) return 0;
    inside = sqrt(inside);
    float begin = max(nearest - inside, 0.3), end = min(nearest + inside, far);
    if (end <= begin) return 0;
    // places at equal angles as the lamp sees them, which are closer together where the light is strong
    float apart = sqrt(apart2 + BULB * BULB);
    float low = atan((begin - nearest) / apart), high = atan((end - nearest) / apart);
    float sum = 0, turn = Turn(pixel), choice = frac(turn * 7 + Begin(pixel) + 0.31);
    for (int i = 0; i < BEAM_STEPS; i++) {
        float t = nearest + apart * tan(lerp(low, high, (i + turn + Begin(pixel) / 16) / BEAM_STEPS));
        float3 from = way * t - l.lamp;
        float away = length(from);
        from /= max(away, 1e-3);
        float left = saturate(1 - away / l.reach);
        // drops send light on more than back: a lamp ahead shows more of its beam than one shining away
        float on = 0.5 + 0.5 * dot(from, -way);
        // within a beam itself the camera would see only a veil over everything
        float clear = smoothstep(1, 7, t);
        float part = Spread(l, from) * left * clear * (0.35 + 1.5 * on * on * on);
        sum += part;
        float share = part / max(sum, 1e-6);
        if (choice < share) {
            lit = way * t;
            choice /= max(share, 1e-6);
        } else {
            choice = (choice - share) / max(1 - share, 1e-6);
        }
    }
    return sum / BEAM_STEPS * (high - low) / apart * thick * exp(-max(nearest, 0) / FADES) * l.core;
}
)"
