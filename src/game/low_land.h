#pragma once
#include <array>
#include <span>
#include <vector>

// Where mist gathers in a city: by the water around it, and in what lies lower than most of its streets.
namespace low_land {

constexpr int kSide = 256;  // places across the land that city_shape::Heights covers
struct Place {
    float floor;  // metres, without the buildings on it
    float much;   // 0 to 1
};

// `heights` as city_shape has them, `side` across, a multiple of kSide; `size` metres the land measures
std::vector<Place> Find(std::span<const float> heights, int side, float size);

}  // namespace low_land
