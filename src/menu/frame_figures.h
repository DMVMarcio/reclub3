#pragma once
#include <vector>

#include "common/frame_parts.h"

// The time that each part of a frame takes, measured, for the profiler
namespace frame_figures {

struct Row {
    frame_parts::Part part;
    float ms[cost::kPlaces];  // a frame, by cost::Place
    float Most() const;
};
struct Counted {
    frame_parts::Count what;
    uint32_t now, most;
};
struct Figures {
    std::vector<Row> rows;           // the slowest first, waiting left out
    float busy[cost::kPlaces] = {};  // all of a frame but the waiting
    std::vector<Counted> counts;     // those there are any of
};

// starts and ends the measuring, which itself takes some time
void Measure(bool on);
const Figures& Now();  // renewed twice a second, each frame while measuring

}  // namespace frame_figures
