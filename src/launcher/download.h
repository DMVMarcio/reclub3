#pragma once
#include <cstdint>

// NVIDIA's DLSS libraries, which their licence does not let the port bring along: fetched from NVIDIA's own repositories
// when the player asks for them, and put beside the executable only if they are the very files expected.
namespace launcher::download {

inline constexpr wchar_t kLibrary[] = L"nvngx_dlss.dll";

enum class Phase { Idle, Connecting, Loading, Checking, Done, Failed };
struct Progress {
    Phase phase = Phase::Idle;
    uint64_t done = 0, whole = 0;  // bytes, whole 0 while unknown
    float speed = 0;               // bytes a second
};

bool Installed();  // the one that enlarges; asked again each second
bool Complete();   // and those of frame generation, on a card that runs it
int Megabytes();   // still to get
void Start();      // what is missing; goes on while the game runs, if it is started before the end
void Cancel();
Progress Now();
void ShowLicense();  // in the browser

}  // namespace launcher::download
