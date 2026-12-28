#pragma once

// Background GitHub Releases update checker and in-place zip updater for ReClub 3.
// Respects RECOMPLAUNCHER=1 (skips self-update when managed by RecompLauncher).
namespace launcher::update_panel {

inline constexpr const char* kCurrentVersion = "1.0.1";
inline constexpr const wchar_t* kRepoApiHost = L"api.github.com";
inline constexpr const wchar_t* kRepoApiPath = L"/repos/DMVMarcio/reclub3/releases/latest";

void Start();
void Cancel();
bool Open();
bool Available();
void Ask();
void Button(float x, float y);  // persistent launcher button when an update is available
void Dialog();                  // popup modal with version info, notes, progress and actions

}  // namespace launcher::update_panel
