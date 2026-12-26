#pragma once
#include <vector>

#include "game/light_sources.h"
#include "gpu/render_hooks.h"

// Falling drops that the lamps around light one by one, and what they do where they land, in place of the console's
// sheets of rain and its flat splashes.
namespace rain {

// game thread
bool Wanted();
void Begin(const scene::Camera& camera, const std::vector<light_sources::Light>& lights);    // the city is drawn
bool Take(const gpu::State& state, const std::vector<uint32_t>* vertices, uint32_t stride);  // a draw to leave out
void Send();   // the game has drawn its rain
float Fell();  // how strong it was since the last call, 0 to 1

// render thread
void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count);

}  // namespace rain

// rings that spread where drops fall on standing water: which way the water leans, in metres of the world
#define RINGS_HLSL \
    R"(
float2 Rings(float2 at, float seconds) {
    float2 sum = 0;
    for (int i = 0; i < 3; i++) {
        float2 turned = i == 1 ? at.yx + 3.7 : at + i * 5.3;
        float2 cell = floor(turned / 0.32), in_cell = frac(turned / 0.32) * 0.32;
        float start = Random(int2(cell) + i * 71), beat = seconds * 1.7 + start * 9;
        float t = frac(beat);
        int2 seed = int2(cell) + int(floor(beat)) * int2(13, 29) + i * 71;
        float2 from = in_cell - 0.16 - (float2(Random(seed), Random(seed + 41)) - 0.5) * 0.12;
        float away = length(from), wave = (away - t * 0.10) / 0.011;
        float slope = sin(wave * 2.2) * exp(-wave * wave) * (1 - t) * (1 - t);
        float2 lean = from / max(away, 1e-3) * slope;
        sum += i == 1 ? lean.yx : lean;
    }
    return sum;
}
)"
