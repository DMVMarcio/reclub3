#pragma once
#include <cstdint>

// NVIDIA's DLSS library, which its licence does not let the port bring along: fetched from NVIDIA's own repository when
// the player asks for it, and put beside the executable only if it is the very file expected.
namespace launcher::download {

inline constexpr wchar_t kLibrary[] = L"nvngx_dlss.dll";

enum class Phase { Idle, Connecting, Loading, Checking, Done, Failed };
struct Progress {
    Phase phase = Phase::Idle;
    uint64_t done = 0, whole = 0;  // bytes, whole 0 while unknown
    float speed = 0;               // bytes a second
};

bool Installed();  // asked again each second
void Start();      // goes on while the game runs, if it is started before the end
void Cancel();
Progress Now();
void ShowLicense();  // in the browser

}  // namespace launcher::download
