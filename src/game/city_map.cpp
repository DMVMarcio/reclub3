#include <iterator>

#include "common/hud.h"
#include "xdk/hle.h"

using namespace kernel;

// The pictures of the cities on the small and the large map are drawn 7 to 15 m beside the streets of the city itself,
// so that a car in the right lane shows left of the street, or past its edge. The cars and marks are where they should
// be; the picture is what gets moved under them.
namespace {

constexpr uint32_t kBounds = 0x507380;  // of each city, 32 bytes: least x, greatest x, ..., +0x10 least z, greatest z
constexpr uint32_t kCity = 0x90;        // map: its city's number

// Where the picture has a street that is at x, z: at x * scale_x + move_x, z * scale_z + move_z. Measured against the
// pavements in the city's own files (city/*/*.graph), street by street.
struct Drawn {
    float move_x, move_z, scale_x, scale_z;
};
constexpr Drawn kDrawn[] = {
    {9.2f, 3.8f, 1.0088f, 0.9997f},    // San Diego
    {-7.7f, -6.3f, 1.0056f, 1.0026f},  // Atlanta
    {14.8f, 0.9f, 0.9955f, 1.0027f},   // Detroit
    {17.4f, 8.6f, 0.9926f, 0.9901f},   // Tokyo
};

}  // namespace

// Draws the city's picture between its bounds: thiscall(float opacity, bool blended)
X86_EXTERN_FUNC(__imp__sub_000BAC30);
X86_FUNC(sub_000BAC30) {
    uint32_t city = R32(ctx.ecx + kCity);
    if (!hud::g_map_aligned || city >= std::size(kDrawn)) return __imp__sub_000BAC30(ctx, base);
    const Drawn& drawn = kDrawn[city];
    float* x = &G<float>(kBounds + city * 32);
    float* z = x + 4;
    const float bounds[] = {x[0], x[1], z[0], z[1]};
    for (int i = 0; i < 2; i++) {
        x[i] = (x[i] - drawn.move_x) / drawn.scale_x;
        z[i] = (z[i] - drawn.move_z) / drawn.scale_z;
    }
    __imp__sub_000BAC30(ctx, base);
    x[0] = bounds[0], x[1] = bounds[1], z[0] = bounds[2], z[1] = bounds[3];
}
