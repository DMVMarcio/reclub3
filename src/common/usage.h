#pragma once
#include <string>

// How busy the computer is, for the overlay. Asked once a second away from the frames, as Windows takes its time.
namespace usage {

struct Reading {
    std::string card;                     // the graphics card's name
    float graphics = -1, processor = -1;  // percent of all of it, below 0 while unknown
    float memory = 0, memory_all = 0;     // the card's, in GB: what this game takes, and what there is
};

Reading Get();  // starts asking at the first call; stops by itself when no one has asked for a while

}  // namespace usage
