#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// One channel of a picture as numbers, and what the letters and pictures are redrawn with (fine_letters.h,
// fine_pictures.h).
namespace planes {

struct Box {
    int x, y, w, h;
};

// A picture as the renderer has it, BGRA in rows without gaps
struct Page {
    std::span<const uint8_t> pixels;
    int w, h;
    std::span<const Box> parts = {};  // pictures of their own on it; none, it is one
};

struct Plane {
    int w, h;
    std::vector<float> at;
    Plane(int width, int height) : w(width), h(height), at(size_t(width) * size_t(height)) {}
    float* Row(int y) { return &at[size_t(y) * size_t(w)]; }
    const float* Row(int y) const { return &at[size_t(y) * size_t(w)]; }
};

// where the middle of an enlarged pixel is among the original ones
inline float Middle(int fine, int finer) { return (float(fine) + 0.5f) / float(finer) - 0.5f; }

// Enlarged through four pixels each way, weighed by where between the middle two a point is
using Weights = std::array<float, 4> (*)(float);
std::array<float, 4> Straight(float f);
std::array<float, 4> Curve(float f);  // the cubic of Catmull and Rom, through every pixel
Plane Enlarge(const Plane& from, int finer, Weights weights);

Plane Reduce(const Plane& from, int finer);  // each pixel the average of its enlarged ones
void Smooth(Plane& p, float wide);           // a bell curve this wide, both ways

// adds what an enlarged picture lacks for its pixels to average those of the page, smoothed this much
void PutRight(Plane& fine, const Plane& page, int finer, float smooth = 0);

}  // namespace planes
