#pragma once
#include "launcher/download.h"
#include "launcher/https.h"

// How each system gets NVIDIA's files from NVIDIA's own repositories, put beside the executable only if they are the very
// ones expected: windows/dlss_files.cpp and linux/dlss_files.cpp.
namespace launcher::dlss_files {

struct Work : https::Transfer {
    std::atomic<download::Phase> phase = download::Phase::Idle;  // moved on to Loading and Checking
};
bool GetEnlarging(Work& work);
bool FramesThere();  // what the renderers of this system need of frame generation
bool GetFrames(Work& work);

}  // namespace launcher::dlss_files
