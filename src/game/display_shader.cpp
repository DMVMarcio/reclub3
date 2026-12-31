#include "game/display_shader.h"

#include <string>
#include <string_view>

#include "common/hud.h"
#include "game/race_display.h"

namespace display_shader {

namespace {

// Between the texture's pixels a curve through 16 of them rounds what bilinear filtering leaves as steps, but blurs.
// Where neighbours differ much, as at the edge of a letter, the way from one to the other is then made as short as a
// pixel of the screen. Softer changes, of glows and shades, keep their length.
constexpr std::string_view kTap = R"(
float4 displaytap(Texture2D t, SamplerState s, float2 uv) {
    float4 plain = t.Sample(s, uv);
    float2 size;
    t.GetDimensions(size.x, size.y);
    float2 dx = ddx(uv) * size, dy = ddy(uv) * size;
    float pixel = max(length(dx), length(dy)); // of the screen, in the texture's
    if (pixel > 0.85) {
        if (pixel < 1.2) return plain;
        // one of the pixel's many would leave steps along lines: its four quarters
        float4 sum = 0;
        [unroll] for (int i = 0; i < 4; i++) {
            float4 c = t.Sample(s, uv + ddx(uv) * (i % 2 ? 0.25 : -0.25) + ddy(uv) * (i / 2 ? 0.25 : -0.25));
            sum += float4(c.rgb * c.a, c.a) / 4;
        }
        return sum.a > 0.002 ? float4(sum.rgb / sum.a, sum.a) : float4(plain.rgb, 0);
    }
    float2 p = uv * size - 0.5, f = frac(p), from = floor(p) + 0.5;
    float2 g = 1 - f;
    float2 w[4] = {g * g * g / 6, (4 - 6 * f * f + 3 * f * f * f) / 6, (4 - 6 * g * g + 3 * g * g * g) / 6,
                   f * f * f / 6};
    float4 sum = 0, low = 1, high = 0;
    float3 dark = 1, bright = 0; // of what shows
    [unroll] for (int y = 0; y < 4; y++) {
        [unroll] for (int x = 0; x < 4; x++) {
            float4 c = t.SampleLevel(s, (from + float2(x - 1, y - 1)) / size, 0);
            if (c.a > 0.01) dark = min(dark, c.rgb), bright = max(bright, c.rgb);
            c.rgb *= c.a; // what is clear has no colour to give
            sum += c * (w[x].x * w[y].y);
            if ((x == 0 || x == 3) && (y == 0 || y == 3)) continue;
            low = min(low, c);
            high = max(high, c);
        }
    }
    float4 range = high - low;
    float steep = clamp(1.4 / pixel, 1, 5);
    float4 along = saturate(((sum - low) / max(range, 0.001) - 0.5) * steep + 0.5);
    float4 c = lerp(sum, low + along * range, smoothstep(0.2, 0.5, range));
    // colour and opacity change at places of their own, so that their ratio could be a colour that is not there
    return c.a > 0.002 ? float4(clamp(c.rgb / c.a, dark, max(dark, bright)), c.a) : float4(plain.rgb, 0);
}
)";

}  // namespace

// the display is drawn without vertex programs, those are of the city in its mirror
bool Wanted(const gpu::State& state) { return hud::g_sharp && race_display::Drawing() && !(state.vs_handle & 1); }

std::string Pixel(std::string hlsl) {
    for (char stage : {'0', '1', '2', '3'}) {
        std::string texture = std::string("tex") + stage;
        if (hlsl.find("Texture2D " + texture + " ") == std::string::npos) continue;
        std::string call = texture + ".Sample(";
        for (size_t at = 0; (at = hlsl.find(call, at)) != std::string::npos;)
            hlsl.replace(at, call.size(), "displaytap(" + texture + ", ");
    }
    return std::string(kTap) + hlsl;
}

}  // namespace display_shader
