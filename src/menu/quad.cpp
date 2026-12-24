#include "menu/quad.h"

// The projection that takes the unit square to the four points (Heckbert, "Fundamentals of Texture Mapping", 2.2.3),
// inverted by its adjugate.
ImVec2 OnRectangle(const Quad& seen, ImVec2 point) {
    const auto& [p00, p01, p10, p11] = seen;
    float dx1 = p10.x - p11.x, dx2 = p01.x - p11.x, sx = p00.x - p10.x + p11.x - p01.x;
    float dy1 = p10.y - p11.y, dy2 = p01.y - p11.y, sy = p00.y - p10.y + p11.y - p01.y;
    float area = dx1 * dy2 - dx2 * dy1;
    if (area == 0) return {-1, -1};
    float g = (sx * dy2 - dx2 * sy) / area, h = (dx1 * sy - sx * dy1) / area;
    float a = p10.x - p00.x + g * p10.x, b = p01.x - p00.x + h * p01.x, c = p00.x;
    float d = p10.y - p00.y + g * p10.y, e = p01.y - p00.y + h * p01.y, f = p00.y;
    float x = (e - f * h) * point.x + (c * h - b) * point.y + (b * f - c * e);
    float y = (f * g - d) * point.x + (a - c * g) * point.y + (c * d - a * f);
    float w = (d * h - e * g) * point.x + (b * g - a * h) * point.y + (a * e - b * d);
    return w == 0 ? ImVec2(-1, -1) : ImVec2(x / w, y / w);
}
