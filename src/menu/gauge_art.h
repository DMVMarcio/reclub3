#pragma once
#include <cstdint>
#include <vector>

// The race's gauges, drawn finer than the console's pictures of them and laid out as those are: what the game cuts out
// of one is in the same place of the other.
namespace gauge_art {

enum class Gauge { Speed175, Speed200, Speed250, Revs6, Revs9, Revs10, Revs16 };  // by where the scale ends
constexpr bool IsSpeed(Gauge gauge) { return gauge <= Gauge::Speed250; }

constexpr int kSide = 128;  // of the console's pictures, both ways

// The player's colour for the display goes over part of a gauge: a pixel is own + tint * colour
struct Picture {
    int side = 0;
    std::vector<uint32_t> own;  // ARGB, top row first
    std::vector<uint8_t> tint;
};

// finer: how many pixels for one of the console's; metric: a speed's scale in kilometres. It ends at 1.6 times the
// number of the one in miles, so that its marks stay where those are
Picture Draw(Gauge gauge, int finer, bool metric);
constexpr float kMetricEnds = 1.6f;

}  // namespace gauge_art
