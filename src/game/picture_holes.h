#pragma once
#include <cstdint>

#include "gpu/texture.h"

// Where the alpha of a picture leaves holes. The game draws whole buildings with an alpha test, as it does leaves and
// railings: only their pictures tell them apart.
namespace picture_holes {

struct Mask;

// render thread: the holes of the picture bound to the first stage, where its alpha is under `limit`; null when it is of
// a format that is not read
const Mask* Of(const gpu::State& state, float limit);
bool Any(const Mask& mask);
// whether more than a little of a triangle is holes, by the places of its corners in the picture
bool Holed(const Mask& mask, const float a[2], const float b[2], const float c[2]);
// how much of a triangle is, 0 to 1
float Open(const Mask& mask, const float a[2], const float b[2], const float c[2]);
// pixels of the picture along the longest side of its box there
float Across(const Mask& mask, const float a[2], const float b[2], const float c[2]);
void Forget();

}  // namespace picture_holes
